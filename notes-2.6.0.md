Phase 7 - rendering pipeline optimization.

What changed in the frame, measured on nine bots at 1280x720:

  frame draw calls        100 -> 19
  static world            50 -> 14   (102 props merged into 8 meshes by material)
  characters              50 -> 5    (one merged skinned mesh per bot)
  view model              2 -> 2
  triangles               84,171 -> 85,023

Static batching. Every static prop that shares a material is merged into one mesh when the
map is built. Collision is untouched; skinned entities are skipped.

One draw per bot. The imported soldier arrives as nine primitives with nine maps. Those maps
go into a texture array - a layer per part, each part's tint baked in at upload - and the
primitives are merged into one skinned mesh per side, with a per-vertex layer index telling
the shader which layer to sample. The model's tiling UVs behave exactly as before at full
resolution. A bot now costs one draw and one joint palette upload instead of nine of each.

Two defects fixed on the way:

- Bare skin, boot soles and webbing on the soldier were rendering almost black. Their
  untextured materials used a radial falloff blob as a "white" map, and those parts have no
  UVs, so they sampled its black corner. They now show their intended colours, so the hands
  read as skin.
- The shadow pass now culls casters against the sun's frustum. It saves nothing yet, because
  the light projection covers the whole map by construction, and nothing at all at LOW, where
  there is no shadow pass. It is in because it is what the pass should do, and it starts
  paying the day the light box is tightened around the player.

Measured, and honestly reported: CPU submission time on this machine does not improve
(8.0 ms before, 8.0 ms after). What a software rasteriser charges for a draw call is not what
a Core 2 Duo charges for one, and this build cannot measure the target hardware. The case for
the phase is the work removed - 81 fewer draw calls per frame, and 8 of 9 skeleton uploads per
bot - not a timer.

Deliberately not done, with reasons in notes-phase7.md: distance LOD (93% of the frame's
triangles are five bots, and a decimated second mesh would buy vertex work that is not the
bottleneck) and instancing (eight world batches and one draw per bot leave nothing repeated
to fold).

Statistics overlay (F4) now reports the draw split by source - world, characters, view model,
smoke - the shadow draws and shadow casters culled, alongside draw calls, triangles, culled
entities, CPU submission, frame time and FPS.

Tests: 2008 engine checks, and the tactics, combat, bomb-flow and net checks all pass.
