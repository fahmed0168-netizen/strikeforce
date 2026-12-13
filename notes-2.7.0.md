Phase 8 - skeletal animation optimization.

The animation path now allocates nothing per frame per bot, and it stops doing work it does
not need.

Measured, nine bots, 1280x720, LOW, three benchmark runs each:

  pose and skinning, p50     0.171 - 0.176 ms  ->  0.052 - 0.057 ms

What changed:

- `ImportedCharacter::pose()` built two fresh matrix vectors per bot per frame. They are
  scratch buffers on the character now, reused.
- `GltfModel::sampleAnimation()` copied the whole node array, names included, on every call.
  It now keeps a pose-only scratch array, rewrites only the nodes the clip animates, and
  restores just those before the next sample.
- `GltfModel::nodeTransforms()` allocated a parent-chain vector per node per call. One reused
  buffer now.
- The per-bot arm solve rebuilt every node transform inside each of its four joint rotations,
  five full passes a frame. A rotated joint now updates only its own subtree. The rendered
  line-up frame is pixel identical to the build before this change, so the arms solve exactly
  as they did.
- A bot that has finished falling stops having its skeleton recomputed until the round
  resets. Late in a round that is several bodies.

Memory over a long run: `--capture-frames 1200` with the process RSS sampled every four
seconds peaked at 274 MB while the map loaded, settled to 257 MB and stayed flat to the end.

Left alone deliberately, with reasons in notes-phase8.md: off-screen bots are still posed,
because the saving is now smaller than the noise in the frame timer and a pose snapping into
place on re-entry is a visible defect.

Honest scale: this phase removes about 0.12 ms a frame on this machine, where pose was 2% of
CPU submission to begin with. The value is that the animation path no longer allocates, which
is what keeps memory flat over a long match, and that it no longer rebuilds transforms it did
not need.

Tests: 2008 engine checks, and the tactics, combat, bomb-flow and net checks pass.
