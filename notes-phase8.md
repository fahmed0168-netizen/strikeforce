# Phase 8 - skeletal animation optimization

## Where the time actually is

Measured before changing anything, nine bots, 1280x720, LOW, three benchmark runs:
pose and skinning cost 0.171 - 0.176 ms of an 8.2 ms CPU submission. That is 2% of the
frame, so this phase is about removing waste rather than finding a hidden cost. On the
target hardware the same work is roughly 0.29 ms, and the ratio will be similar.

## Allocations removed from the per-frame path

Every bot was allocating on every frame in three places:

- `ImportedCharacter::pose()` built two fresh `std::vector<glm::mat4>` (local and world)
  per bot per frame. They are now scratch buffers on the character, reused.
- `GltfModel::sampleAnimation()` constructed a full copy of the node array for every call,
  strings included. It now copy-assigns into a reused buffer, so the vector stops
  allocating once the game is running.
- `GltfModel::nodeTransforms()` allocated a parent-chain vector per node per call. It is
  now one buffer, cleared per node.

## Redundant work removed

A bot that has finished falling is not going to move until the round resets, so its
skeleton stops being recomputed: the corpse keeps the pose and transform it fell into.
That matters late in a round, when several bodies are on the floor.

## Result

| | pose and skinning, p50 |
| --- | --- |
| before | 0.171 - 0.176 ms |
| allocations removed | 0.089 - 0.097 ms |
| node copy gone too | 0.084 - 0.089 ms |
| arm solve updates only its subtree | 0.052 - 0.057 ms |

Roughly half, about 0.08 ms a frame here. Worth saying plainly: 0.08 ms is 1% of this
machine's submission time, and it will stay small on his. The phase's value is that the
animation path no longer allocates per frame per bot, which is what the spec asked for and
what keeps memory flat over a long match.

## Still to do in this phase

- Done: `sampleAnimation` no longer copies `GltfNode` at all. It keeps a pose-only scratch
  array, rewrites only the nodes the clip animates, and restores just those at the start of
  the next sample. The gain over the reused-buffer version was small, 0.005 ms, because the
  node names were short enough to sit inside the string object rather than on the heap. It
  is still the right shape: the per-frame path now allocates nothing and copies no strings.
- The arm solve only runs when the bot is actually holding something, but it rebuilt every
  node transform inside each of its four joint rotations per bot, five full passes a frame.
  Done: a rotated joint now updates only its own subtree, so the world array stays correct
  without a full rebuild. The rendered line-up frame is pixel identical to the previous
  build, which is the check that the arms still solve the same way.
- Whether off-screen bots should keep being posed at all, and if not, how to avoid a visible
  snap when they come back into view. Leaning towards no change: pose is now 0.05 ms for the
  whole team, and a snap on re-entry is a visible defect for a saving smaller than the noise
  in the frame timer.
- Off-screen posing: left alone. Pose is now 0.052 ms for the whole team, and a body that
  snaps into a different pose as it comes back into view is a visible defect for a saving
  smaller than the noise in the frame timer.
- Long-run memory: measured with `--capture-frames 1200` while sampling the process's RSS
  every four seconds. It peaked at 274 MB while the map and textures loaded, settled to
  257 MB, and stayed there for the rest of the run - the last three samples are identical and
  the end value is below the post-load peak. No growth over 1200 frames of a live match with
  bots, which matches the code: the animation path no longer allocates per frame per bot.
  `--capture-seconds` is not usable for this: it runs in simulated time, so a long capture
  takes far longer in wall clock than its argument suggests.
