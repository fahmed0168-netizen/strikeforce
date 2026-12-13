# STRIKEFORCE v2.10.0 - Phase 11, embedded asset system

## The problem

`BuiltinAssets.cpp` was 5.8 MB of one escaped string literal per asset. 23 of
the 36 literals were longer than the 65,536 characters the C++ standard
guarantees a compiler will accept; the longest was 422,576 characters, 6.4x the
limit. That is where the portability warnings came from.

## The change

The generator now writes one resource pack: a single contiguous byte array
holding every asset end to end at 16 byte alignment, with an index of name,
offset, size and FNV-1a 64 fingerprint. No string literal is involved, so no
compiler length limit applies, and every accessor is pointer arithmetic into
the pack - no allocation, no runtime assembly, no per-asset special cases.

The generated file records the fingerprint of the pack it was built from, and
the binary recomputes that fingerprint from the bytes it actually carries, so a
stale bake is detectable at run time rather than audible as silence.

Generation is deterministic: the same input files produce the file byte for
byte (same SHA-256 on a rerun). Order is fixed, padding is zero, nothing time or
machine dependent is written.

## Proof

* All 36 assets extracted from the old file compare identical with their slices
  of the new pack. Representation only; sizes unchanged.
* `--asset-check` with a loose `Assets/` folder: 36 assets, 36 external, 36
  identical, 0 differing. With no `Assets/` folder at all: 36 baked only, 0
  failures.
* `sf_tests` 2061 checks, 0 failures (2038 before). Every flow check passes:
  combat, bomb, net, duel, pickup, grenade, bomb site, tactics.
* Build log: 0 warnings.
* Frame numbers unchanged at LOW 1280x720: cpu_submit p50 11.873 ms, frame p50
  256.213 ms, draws 19, triangles 85,023.

## Size

The data was always in the executable; only its written form changed.

| | v2.9.0 | v2.10.0 |
|---|---|---|
| Windows exe | 5,560,832 B | 5,564,928 B (+4,096, +0.07%) |
| Release zip | 16,408,966 B | 16,410,723 B (+1,757) |
| Linux exe | 3,924,944 B | 3,927,152 B |

## Clean room

The release zip was extracted into an empty directory and the game run from
that copy alone, with the settings file deleted first: it starts, finds its
assets inside the extracted folder, and the asset check reports 36 of 36
external files identical to the baked pack.
