# STRIKEFORCE v2.11.0 - Phase 12, version and documentation cleanup

## One version, everywhere

The version is generated from `CMakeLists.txt` into `Core/Version.h`, and every
surface reads it: the window title, the debug overlay, the startup log,
`--version` and the test suite. Two stale labels were still in the source and are
gone: the window title fell back to "STRIKEFORCE - Milestone 2" when combat was
compiled out, and the debug overlay printed "STRIKEFORCE  MILESTONE 2" in the
same build. Both now print the generated version string.

## Unused field removed

`WeaponDefinition::cost` was parsed from the weapon file and never read
anywhere; `price` is the field the buy menu and the economy use, and every block
carried both with the same value. The field is gone, `Assets/Data/weapons.wpn`
lost its duplicate lines, and the parser still reads and discards a `cost` key so
an older data file keeps loading. That changed the baked pack: 2,924 to 2,802
bytes of weapon data, pack fingerprint `2ef5ad312e4fec8a`.

## Documentation checked against the code

`README.md` and `DEVELOPMENT_STATUS.md` were rewritten from the source rather
than from memory. Corrected, among others:

* Bot count: the README still described "three enemy bots". Nine bots fill a
  default 5v5, four allies and five opponents, with four difficulty levels.
* Bot difficulty, positional audio and weapon pickup were listed as unfinished.
  All three are implemented and are now described as they behave.
* Multiplayer: the README said there is no client-side prediction. There is, and
  `--net-check` measures the replay error. What is still missing is stated
  instead: no lag compensation, no matchmaking, no chat, unencrypted LAN UDP.
* Graphics requirements now name the actual LOW preset (no shadow pass, no
  anisotropy, two point lights, particles and effects off) and say plainly that
  MEDIUM and HIGH have never run on the target card.
* Test totals were stale; the documents now quote 2,071 checks.
* A stray table row left in the middle of the README's prose is gone, the
  weapon field list no longer mentions `cost`, and the layout section matches the
  current file tree.
* `LICENSES/THIRD_PARTY.md` was missing miniaudio, which the audio device, the
  mixer and the WAV decoding all depend on.

## New tests

`sf_tests` went from 2,061 to 2,071 checks. The additions read the documents and
the sources themselves: `README.md` and `DEVELOPMENT_STATUS.md` must contain the
generated version string, no source file may carry its own milestone label, every
weapon has an id and a name, every weapon except the free melee knife has a price,
and the weapon data file carries no retired `cost` key.

## State

`sf_tests` 2,071 checks, 0 failures. `--asset-check`: 36 assets, 36 external
files identical to the baked pack, 0 differing. Build log: 0 warnings. Frame
numbers unchanged: cpu_submit p50 11.87 ms, draws 19, triangles 85,023.
