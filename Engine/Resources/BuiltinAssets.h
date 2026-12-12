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

} // namespace builtin
} // namespace sf
