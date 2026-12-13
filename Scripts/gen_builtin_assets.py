#!/usr/bin/env python3
"""Bakes the data files the game needs into the executable.

A shipped game must not depend on a folder next to the exe being found: on
Windows a shortcut, a zip preview or a copy of just the exe all break a
file-relative lookup, and the failure looks like "no sounds, no map". Everything
here is baked in, so there is nothing to find.

The baked data is one resource pack: a single byte array holding every asset end
to end, with an index of name, offset, size and fingerprint. The previous form
was one escaped string literal per asset, which is outside what the C++
standard guarantees past 65,536 characters and makes each compiler warn in its
own dialect. A byte array has no length limit, the pack is contiguous so every
accessor is pointer arithmetic, and the output is deterministic: the same input
files always produce the same bytes and the same fingerprints.

Writes Engine/Resources/BuiltinAssets.cpp.
"""

import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "Engine", "Resources", "BuiltinAssets.cpp")
SOUND_DIR = os.path.join(ROOT, "Assets", "Sounds")
WEAPON_FILE = os.path.join(ROOT, "Assets", "Data", "weapons.wpn")
TEXTURE_DIR = os.path.join(ROOT, "Assets", "Textures")

SOUND_ORDER = [
    "pistol-shot", "rifle-shot", "smg-shot", "shotgun-shot", "sniper-shot",
    "machinegun-shot", "knife-swing", "dry-fire", "reload", "hit-marker",
    "kill-marker", "footstep", "jump", "land", "bomb-beep", "bomb-planted",
    "bomb-defused", "round-start", "round-win", "round-lose", "purchase",
    "smoke-pop", "flash-bang",
]

FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = (1 << 64) - 1

BYTES_PER_LINE = 16
ALIGNMENT = 16


def fnv1a64(data):
    value = FNV_OFFSET
    for byte in data:
        value = ((value ^ byte) * FNV_PRIME) & MASK64
    return value


def texture_files():
    """Every texture in Assets/Textures, so a missing folder cannot strip the
    map back to procedural surfaces."""
    if not os.path.isdir(TEXTURE_DIR):
        return []
    names = sorted(n for n in os.listdir(TEXTURE_DIR) if n.lower().endswith(".jpg"))
    return [(os.path.splitext(n)[0], os.path.join(TEXTURE_DIR, n)) for n in names]


def collect():
    """Every baked asset in a fixed order, as (pack name, stem, bytes).

    Pack names are the on-disk layout, capital letters included, so the asset
    check can compare a pack entry against the loose file of the same name on a
    case-sensitive filesystem.
    """
    entries = []
    with open(WEAPON_FILE, "rb") as handle:
        entries.append(("Data/weapons.wpn", "weapon", handle.read()))
    for name in SOUND_ORDER:
        path = os.path.join(SOUND_DIR, name + ".wav")
        if not os.path.exists(path):
            continue
        with open(path, "rb") as handle:
            entries.append(("Sounds/%s.wav" % name, name, handle.read()))
    for name, path in texture_files():
        with open(path, "rb") as handle:
            entries.append(("Textures/%s.jpg" % name, name, handle.read()))
    return entries


def lay_out(entries):
    """Pack bytes with every asset 16 byte aligned, plus the index rows.

    The alignment is so a decoder reading 4 byte words off the front of an entry
    never sits on an odd address; the padding is zero, so the pack is a pure
    function of the input files.
    """
    pack = bytearray()
    rows = []
    for pack_name, stem, data in entries:
        while len(pack) % ALIGNMENT:
            pack.append(0)
        rows.append((pack_name, stem, len(pack), len(data), fnv1a64(data)))
        pack.extend(data)
    while len(pack) % ALIGNMENT:
        pack.append(0)
    return rows, bytes(pack)


def emit_pack(lines, pack):
    lines.append("const int kPackSize = %d;" % len(pack))
    lines.append("")
    lines.append("const unsigned char kPack[kPackSize] = {")
    for start in range(0, len(pack), BYTES_PER_LINE):
        chunk = pack[start:start + BYTES_PER_LINE]
        lines.append("    " + ",".join("0x%02x" % byte for byte in chunk) + ",")
    lines.append("};")
    lines.append("")


def emit_table(lines, rows):
    lines.append("const int kAssetCount = %d;" % len(rows))
    lines.append("")
    lines.append("const PackEntry kAssets[kAssetCount] = {")
    for pack_name, stem, offset, size, hashed in rows:
        lines.append('    {"%s", "%s", %d, %d, 0x%016xULL},'
                     % (pack_name, stem, offset, size, hashed))
    lines.append("};")
    lines.append("")


ACCESSORS = """int packSize() { return kPackSize; }

unsigned long long packHash() { return hashBytes(kPack, kPackSize); }

unsigned long long packHashBaked() { return kPackHashValue; }

int assetCount() { return kAssetCount; }

const char* assetName(int index) {
    const PackEntry* entry = entryAt(index);
    return entry != nullptr ? entry->name : nullptr;
}

const void* assetData(int index) {
    const PackEntry* entry = entryAt(index);
    return entry != nullptr ? static_cast<const void*>(kPack + entry->offset) : nullptr;
}

int assetSize(int index) {
    const PackEntry* entry = entryAt(index);
    return entry != nullptr ? static_cast<int>(entry->size) : 0;
}

unsigned long long assetHash(int index) {
    const PackEntry* entry = entryAt(index);
    return entry != nullptr ? entry->hash : 0ULL;
}

const char* weaponData() {
    return reinterpret_cast<const char*>(kPack + kAssets[kWeaponFirst].offset);
}

int weaponDataSize() { return static_cast<int>(kAssets[kWeaponFirst].size); }

int soundCount() { return kSoundCount; }

const char* soundName(int index) {
    if (index < 0 || index >= kSoundCount) return nullptr;
    return kAssets[kSoundFirst + index].stem;
}

const void* soundData(int index) {
    if (index < 0 || index >= kSoundCount) return nullptr;
    return static_cast<const void*>(kPack + kAssets[kSoundFirst + index].offset);
}

int soundSize(int index) {
    if (index < 0 || index >= kSoundCount) return 0;
    return static_cast<int>(kAssets[kSoundFirst + index].size);
}

int textureCount() { return kTextureCount; }

const char* textureName(int index) {
    if (index < 0 || index >= kTextureCount) return nullptr;
    return kAssets[kTextureFirst + index].stem;
}

const void* textureData(int index) {
    if (index < 0 || index >= kTextureCount) return nullptr;
    return static_cast<const void*>(kPack + kAssets[kTextureFirst + index].offset);
}

int textureSize(int index) {
    if (index < 0 || index >= kTextureCount) return 0;
    return static_cast<int>(kAssets[kTextureFirst + index].size);
}"""


def main():
    entries = collect()
    rows, pack = lay_out(entries)

    sounds = [row for row in rows if row[0].startswith("Sounds/")]
    textures = [row for row in rows if row[0].startswith("Textures/")]
    weapon = rows[0]

    lines = []
    lines.append("// Generated by Scripts/gen_builtin_assets.py. Do not edit by hand.")
    lines.append("// One resource pack: every baked asset as bytes, addressed by the index below.")
    lines.append("// Regenerating from the same input files produces this file byte for byte.")
    lines.append('#include "Resources/BuiltinAssets.h"')
    lines.append("")
    lines.append("namespace sf {")
    lines.append("namespace builtin {")
    lines.append("namespace {")
    lines.append("")
    lines.append("struct PackEntry {")
    lines.append("    const char* name;")
    lines.append("    const char* stem;")
    lines.append("    unsigned offset;")
    lines.append("    unsigned size;")
    lines.append("    unsigned long long hash;")
    lines.append("};")
    lines.append("")

    emit_pack(lines, pack)
    emit_table(lines, rows)

    lines.append("const int kWeaponFirst = %d;" % rows.index(weapon))
    lines.append("const int kSoundFirst = %d;" % rows.index(sounds[0]))
    lines.append("const int kSoundCount = %d;" % len(sounds))
    lines.append("const int kTextureFirst = %d;" % rows.index(textures[0]))
    lines.append("const int kTextureCount = %d;" % len(textures))
    lines.append("")
    lines.append("const unsigned long long kPackHashValue = 0x%016xULL;" % fnv1a64(pack))
    lines.append("")
    lines.append("const PackEntry* entryAt(int index) {")
    lines.append("    if (index < 0 || index >= kAssetCount) return nullptr;")
    lines.append("    return &kAssets[index];")
    lines.append("}")
    lines.append("")
    lines.append("unsigned long long hashBytes(const unsigned char* bytes, int size) {")
    lines.append("    unsigned long long value = 0xcbf29ce484222325ULL;")
    lines.append("    for (int i = 0; i < size; ++i) {")
    lines.append("        value ^= bytes[i];")
    lines.append("        value *= 0x100000001b3ULL;")
    lines.append("    }")
    lines.append("    return value;")
    lines.append("}")
    lines.append("")
    lines.append("} // namespace")
    lines.append("")
    lines.append(ACCESSORS)
    lines.append("")
    lines.append("} // namespace builtin")
    lines.append("} // namespace sf")
    lines.append("")

    with open(OUT, "wb") as handle:
        handle.write("\n".join(lines).encode("utf-8"))

    print("baked %d sounds, %d textures and %d bytes of weapon data into a %d byte pack (%s)"
          % (len(sounds), len(textures), weapon[3], len(pack), OUT))
    print("pack fingerprint 0x%016x" % fnv1a64(pack))


if __name__ == "__main__":
    main()
