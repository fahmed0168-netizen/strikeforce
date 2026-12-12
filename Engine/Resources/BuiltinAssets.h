#pragma once

namespace sf {
namespace builtin {

/// Weapon table baked into the executable, so the game runs with no data files
/// next to it.
const char* weaponData();
int weaponDataSize();

/// Sound effects baked into the executable, same reason.
int soundCount();
const char* soundName(int index);
const void* soundData(int index);
int soundSize(int index);

/// Textures baked into the executable, so the map keeps its real surfaces even
/// when the Assets folder is missing.
int textureCount();
const char* textureName(int index);
const void* textureData(int index);
int textureSize(int index);

} // namespace builtin
} // namespace sf
