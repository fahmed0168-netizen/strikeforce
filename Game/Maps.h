#pragma once

#include <string>

#include <glm/glm.hpp>

#include "Game/MapBuilder.h"
#include "Physics/Collision.h"
#include "Resources/GpuResources.h"
#include "Scene/Scene.h"

namespace sf {

/// Where each side starts on a map. Slot 0 of the attacking side is the
/// player's spawn; the rest are the bots' individual spots, so a map can place
/// ten bodies without them standing in each other.
struct MapSpawns {
    SpawnPoint attacker;
    SpawnPoint attackerSlots[5];
    SpawnPoint defenderSlots[5];
};

/// One selectable map. The table is the single list the menu, the command line
/// and the checks all read, so a map cannot exist in one place and not another.
struct MapDefinition {
    const char* id;
    const char* name;
    const char* tagline;
};

int mapCount();
const MapDefinition& mapAt(int index);
/// Index of a map id, or -1 when there is no such map.
int mapIndexOf(const std::string& id);
/// A map's one piece of high ground, for the bot route check. A map without
/// any returns a zero vector and the check skips that leg.
glm::vec3 mapHighGround(const std::string& id);

/// The map a fresh install starts on.
const char* defaultMapId();

/// Builds the named map into the scene and the collision world. Falls back to
/// the default map, with a warning, when the id is unknown, so a bad setting
/// never leaves the game with no level.
SpawnPoint buildMap(Scene& scene, GpuResources& resources, CollisionWorld& world,
                    const std::string& id, bool useAnisotropy, ArenaHandles* handles,
                    BombSites* sites, MapSpawns* spawns);

} // namespace sf
