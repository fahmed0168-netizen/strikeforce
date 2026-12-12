# Asset credits

Every asset in this repository is either original work for this project or is
released under a licence that allows commercial use and redistribution. The
source and any required attribution are listed below.

## Textures

All textures below come from **Poly Haven** (https://polyhaven.com), released
under **CC0 1.0 Universal (public domain dedication)**: no attribution required,
commercial use allowed, redistribution allowed. Each licence was confirmed on
the asset's own page at the URL given before the file was downloaded.

Fetched 2026-12-12. Downscaled to 512x512 JPEG for this project; the originals
are 1024x1024. Each material ships its diffuse, OpenGL-convention normal map and
roughness map from the same source, so the maps line up with the colour.

| Files | Asset | Licence | Source |
| --- | --- | --- | --- |
| `brick_4_diff.jpg`, `brick_4_nor.jpg`, `brick_4_rough.jpg` | Brick 4 | CC0 1.0 | https://polyhaven.com/a/brick_4 |
| `asphalt_02_diff.jpg`, `asphalt_02_nor.jpg`, `asphalt_02_rough.jpg` | Asphalt 02 | CC0 1.0 | https://polyhaven.com/a/asphalt_02 |
| `corrugated_iron_02_diff.jpg`, `corrugated_iron_02_nor.jpg`, `corrugated_iron_02_rough.jpg` | Corrugated Iron 02 | CC0 1.0 | https://polyhaven.com/a/corrugated_iron_02 |
| `wood_planks_dirt_diff.jpg`, `wood_planks_dirt_nor.jpg`, `wood_planks_dirt_rough.jpg` | Wood Planks Dirt | CC0 1.0 | https://polyhaven.com/a/wood_planks_dirt |

A fifth set (Metal Plate, https://polyhaven.com/a/metal_plate) was downloaded
and evaluated for the weapon and then dropped: on the rifle it read as bright
galvanised yellow. Its files are not part of this repository or the build.

Poly Haven's licence terms: https://polyhaven.com/license

### Redistribution of the converted files

The files shipped here are not the original downloads: each was resized from
1024x1024 to 512x512 and re-encoded as JPEG, and the bytes are also compiled
into `STRIKEFORCE.exe` so the game has them when the `Assets` folder is missing.
The licence page states, for every asset on the site:

> Our assets are all licensed as CC0, which is effectively Public Domain even in
> jurisdictions that do not support the Public Domain.
>
> - You can use our assets for any purpose, including commercial work.
> - You do not need to give credit or attribution when using them (although it is appreciated).
> - You can redistribute them, share them around, include them when sharing your own work, or even in a product you sell.

CC0 places no condition on modified or converted copies, so resizing,
re-encoding and embedding them in a distributed executable are all covered, and
no attribution is required. The source URLs above are kept so any of these files
can be traced back to the original and re-downloaded at full resolution.

## Models

`Assets/Models/rifle.glb`: Lightning Pump Action Rifle by LonesomeDucky.
CC0 1.0 Universal, confirmed on the [OpenGameArt asset page](https://opengameart.org/content/lightning-pump-action-rifle).
Fetched 2026-12-12. The game uses the model and its base-colour texture.

`Assets/Models/soldier.glb`: "Soldier" by vinish.dev.
**[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)** (attribution required), stated on the
[model index page](https://vinish.dev/free-3d-models/people) and downloaded
directly from https://models.vinish.dev/people/soldier.glb on 2026-12-12.
The source states the models are released under Creative Commons Attribution
4.0, that commercial use and modification are allowed, and that the only
condition is credit.

Required credit line, included in this file in the game archive:

> "Soldier" by vinish.dev (https://vinish.dev/free-3d-models/), CC BY 4.0

Changes made for this project: base-colour textures downscaled to fit a 512 px
budget; the nine source materials are kept as separate draws; a second team
variant is generated at load time (wider helmet and a radio pack weighted to the
chest joint); the crouch, shoot, reload and death poses are authored here on the
imported skeleton by rotating its joints, because the source file ships only
Idle, Walk and Run. The mesh, its skinning and the three source clips are
otherwise unmodified.

## Recorded sound effects

Fetched 2026-12-12. Each recording was cut into a short effect and converted to mono PCM.

| Game files | Source recording | Licence |
| --- | --- | --- |
| `rifle-shot.wav` | AK recording from [The Free Firearm Sound Library](https://opengameart.org/content/the-free-firearm-sound-library), Ben Jaszczak, Brian Nelson, Kevin Heras and Matthew Nanney, via the library's audio preview | CC0 1.0 Universal |
| `footstep.wav`, `land.wav` | [Footsteps, Shoe on Concrete](https://bigsoundbank.com/footsteps-shoe-on-concrete-s0514.html), Joseph Sardin | CC0 1.0 Universal |
| `reload.wav`, `dry-fire.wav` | [Lock](https://bigsoundbank.com/lock-s0191.html), Joseph Sardin; recorded mechanical foley, not an actual reload recording | CC0 1.0 Universal |

## Generated content

The other weapon models, map geometry, fallback character models, the HUD, the
procedural textures that remain (hazard stripes, sandbag fabric, emissive lamp
face, HUD font) and the sound effects not listed above are generated by the scripts in
`Scripts/` or built in code. They are original to this project.

## Libraries

See `LICENSES/THIRD_PARTY.md`.
