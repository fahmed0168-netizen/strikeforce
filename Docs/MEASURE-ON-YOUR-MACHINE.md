# Measuring STRIKEFORCE on your machine

This is the Phase 15 check: how the game runs on the target hardware, a Core 2 Duo
E8400 with a GeForce GT 210 and 8 GB of RAM, on Windows x64 and OpenGL 3.3. It
takes about fifteen minutes and nothing is installed.

## Before you start

Unzip the folder somewhere simple, such as `C:\STRIKEFORCE`. Do not run it from
inside the zip preview: Windows will put the files in a temporary folder and the
settings file will be lost.

Check the driver version first. Open the Start menu, type `dxdiag`, press Enter,
wait for the bar to fill, then click "Save All Information". Send that file back
with the rest. It records the GPU, the driver version and the OpenGL level, which
is the one thing I cannot check from here.

## The measured run

1. Double-click **BENCHMARK.bat** in the same folder as the game.
2. Leave it alone until it says Done. It runs the version check and three
   nine-bot benchmarks: 800x600 LOW, 1280x720 LOW, and 1280x720 MEDIUM.
3. It writes `measurements.txt` next to itself. Send that file back.

Each benchmark line looks like this:

```
BENCHMARK_5V5 preset=LOW res=1280x720 sampled=60 ... cpu_submit_p50=9.110
cpu_submit_p95=11.553 ms_p50=137.629 ms_p95=179.159 tris_p50=6687 ...
```

- `cpu_submit_p50` and `cpu_submit_p95` are the CPU time to submit a frame, median
  and 95th percentile. This is the number that matters on your CPU.
- `ms_p50` and `ms_p95` are whole-frame times as the game measured them.
- `tris_p50` is triangles submitted in the middle frame.
- `sampled=60 live=60 all_armed=60` means sixty frames were measured with the
  match actually running.

## The play run

1. Double-click **STRIKEFORCE.exe**.
2. On the menu, leave the quality on LOW. Press **F2** if it is not already LOW.
3. Press **PLAY** and play a full match. Nine bots are in it.
4. Press **F4** once: the top left then shows FPS, frame time, CPU time, draws,
   triangles and the bot states. Play for two or three minutes with it on and
   watch whether the numbers stay steady or swing.
5. Press **F12** at any moment that looks typical, and again during the heaviest
   moment you find (a firefight with smoke, several bodies in view).
6. Play one round of deathmatch as well: Esc, Settings, "Game mode" row, change it
   to DEATHMATCH, back out, PLAY. That mode is new in this build and it has not
   been run on your card yet.

## What to send back

- `measurements.txt`
- The dxdiag file
- The screenshots from F12, if any looked wrong

## What counts as a pass

- The game starts and reaches the menu without an error box.
- The console window that opens with the game prints an OpenGL version of at least
  3.3 and no shader compile errors.
- Frame times in the benchmark stay in the same range from the median to the 95th
  percentile: a large gap means stutter, and stutter is the thing I would fix.
- A full match plays to the end without a crash, and the frame rate holds up in a
  firefight rather than only in an empty corridor.
- If something is slow, the number that says so is `cpu_submit_p95` on your CPU or
  a wide `ms_p95` against `ms_p50`.

## What I am not claiming

I have not measured this on your hardware, so I am not telling you a frame rate.
The numbers above are what the machine reports, and the pass or fail is read from
them. If they come back bad, the phase is not done and I fix what the numbers
point at.
