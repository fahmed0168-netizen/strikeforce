#pragma once

#include <glm/glm.hpp>

#include "Physics/Collision.h"
#include "Resources/GpuResources.h"
#include "Scene/Scene.h"

namespace sf {

/// Spawn point produced by the map builder. The position is at the feet.
struct SpawnPoint {
    glm::vec3 feetPosition{0.0f, 0.0f, 0.0f};
    float yawDegrees = -90.0f;
    float pitchDegrees = 0.0f;
};

/// Builds the test environment: an original industrial yard plus the Milestone 2
/// movement course. The collision world is filled with the same boxes that are
/// drawn, so what the player sees is exactly what the player collides with.
struct ArenaHandles {
    uint32_t boxMesh = 0;
    uint32_t weaponMaterial = 0;
    uint32_t targetMaterial = 0;
};

SpawnPoint buildTestArena(Scene& scene, GpuResources& resources, CollisionWorld& world,
                          bool useAnisotropy, ArenaHandles* handles = nullptr);

/// Where the two bomb sites are, in world space.
struct BombSites {
    glm::vec3 siteA{0.0f};
    glm::vec3 siteB{0.0f};
};

/// The match map: two bomb sites at opposite ends of the north half, a mid
/// wall with three openings, attacker and defender spawns at opposite ends.
/// Built from the same boxes the collision world uses.
SpawnPoint buildBombMap(Scene& scene, GpuResources& resources, CollisionWorld& world,
                        bool useAnisotropy, ArenaHandles* handles, BombSites* sites);

/// The second match map: a furnace block in the middle of a 72 by 56 metre
/// foundry, two lanes down the sides joined by a walkway along the east wall,
/// and a site at each end of the furnace.
SpawnPoint buildFoundryMap(Scene& scene, GpuResources& resources, CollisionWorld& world,
                           bool useAnisotropy, ArenaHandles* handles, BombSites* sites);

} // namespace sf
