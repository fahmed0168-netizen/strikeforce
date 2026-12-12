#pragma once

#include <string>

#include "Graphics/Mesh.h"

namespace sf {

/// Where a weapon's muzzle sits in view space, so the flash and the sound line
/// up with the barrel instead of floating in front of the gun.
struct WeaponGeometry {
    float muzzleZ = -0.55f;
    float muzzleY = 0.0f;
    float triangleCount = 0.0f;
};

/// Builds the held weapon as one mesh: receiver, handguard, barrel, sights,
/// magazine, grip and stock, with the tapers and vents that make the silhouette
/// read as a firearm rather than as a stack of boxes.
MeshData buildWeaponMesh(const std::string& weaponId, WeaponGeometry* geometry = nullptr);

/// Gloved hands and forearms gripping the weapon, as their own mesh so they can
/// use a fabric material.
MeshData buildWeaponHandsMesh(const std::string& weaponId);

/// Gloved hands and forearms for an imported weapon. The coordinates are in the
/// imported mesh's own space: stock at z = 0, muzzle towards -z, bore along y = 0.
MeshData buildImportedRifleHands();
MeshData buildGripHands(const glm::vec3& support, bool hasSupport);

} // namespace sf
