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

## Part 2 - the asset check

`--asset-check` proves the pack the binary carries, in two environments:

| environment | result |
|---|---|
| loose `Assets/` folder beside the exe | 36 assets, external 36, identical 36, differing 0, baked only 0 |
| no `Assets/` folder anywhere | 36 assets, external 0, baked only 36, failures 0 |

For each asset it recomputes the FNV-1a fingerprint of the bytes in the binary
and compares it with the one the generator recorded, checks the payload really
is the file its name claims (`RIFF`/`WAVE`, JPEG `FFD8FF`, the weapon table
header), and when a loose file exists it compares that file byte for byte
against the pack entry. It exits non-zero on any mismatch, so a packaging change
that drops a sound or ships a stale bake fails the check rather than the sound.

`sf_tests` grew from 2038 to 2061 checks: the pack fingerprint equals the baked
one, every entry is addressable and hashes to its index fingerprint, every sound
is a RIFF/WAVE and every texture a JPEG, the payload total plus 16 byte padding
accounts for the whole pack, and the named sound/texture accessors agree with
the uniform index.

One real fix fell out of it: the pack names use the on-disk layout
(`Sounds/`, `Textures/`, `Data/`) rather than lowercase, because the check
compares a pack entry with the loose file of the same name and Linux is
case-sensitive. Without that the external comparison silently found no files at
all and reported "baked only" - a check that passes while testing nothing, which
is the failure mode this phase exists to remove.

Also removed the one compiler warning left in the build: `UI/Hud.cpp` formatted
a slot number into `char slot[8]`, which `-Wformat-truncation` flagged for any
`size_t` above 8 digits. Now 24. Build log: 0 warnings.
