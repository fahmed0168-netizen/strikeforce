# Phase 11 - embedded asset system

## What was wrong

`Engine/Resources/BuiltinAssets.cpp` was 5,815,008 bytes of one escaped string
literal per asset. Measured on the file as it stood at v2.9.0 (`38a366e`):

| | |
|---|---|
| baked assets | 36 (1 weapon table, 23 sounds, 12 textures) |
| literals | 36 |
| literals longer than 65,536 characters | 23 |
| longest literal | 422,576 characters (`flash-bang.wav`, 105,644 bytes) |

65,536 characters is the length the C++ standard requires every compiler to
accept. The longest literal was 6.4x that, and 23 of 36 were over it. That is a
portability problem rather than a crash: MSVC's limit was 16,380 characters on
older toolsets, Clang warns with `-Woverlength-strings` in C++ mode, and GCC
warns in C mode (4,095) though it happens to stay quiet in C++.

## What it is now

One resource pack. `Scripts/gen_builtin_assets.py` writes a single byte array,
`kPack`, holding every asset end to end at 16 byte alignment, plus an index of
name, stem, offset, size and FNV-1a 64 fingerprint per asset. No string literal
is involved anywhere, so no compiler length limit applies, and the accessors are
pointer arithmetic into a contiguous block: no per-asset special cases, no
allocation, no runtime assembly.

The generated file carries `packHashBaked()`, the fingerprint of the pack it was
generated from, and `packHash()` recomputes it from the bytes that are actually
in the binary, so a stale or hand-edited bake is detectable at run time.

## Equivalence

The change is representation only. Every one of the 36 assets was extracted from
the old file and compared with its slice of the new pack: 36 of 36 identical,
no asset missing, no asset added. `soundSize`, `textureSize` and
`weaponDataSize` return the same numbers as before.

Generated file size went 5,815,008 to 7,723,841 bytes (hex bytes cost 5
characters each against 4 for `\xNN`); the data itself is 1,452,688 bytes and
the Linux executable went 3,924,944 to 3,927,040 bytes, +2,096 (+0.05%) for the
index table, the fingerprints and the alignment padding.

Determinism: running the generator twice produces the same SHA-256
(`7d605707...`), because the order is fixed (weapon, sounds in `SOUND_ORDER`,
textures sorted by name), the padding is zero, and nothing time- or
machine-dependent is written.

## Regression evidence

Same sitting, same box, LOW 1280x720:

| | v2.9.0 | v2.10.0 part 1 |
|---|---|---|
| cpu_submit p50 | 11.88-11.98 ms | 11.873 ms |
| frame p50 | 256-257 ms | 256.213 ms |
| draws max | 19 | 19 |
| triangles | 85,023 | 85,023 |

`sf_tests` 2038 checks, 0 failures. Every flow check passes: combat, bomb,
net, duel, pickup, grenade, bomb site, tactics. Build log: 0 warnings.
