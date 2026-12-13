#include "Maps.h"

#include <cstring>

#include "Core/Log.h"

namespace sf {
namespace {

// The list the menu, the command line and the checks read. Order is the order
// the menu shows them in; the first entry is the default.
const MapDefinition kMaps[] = {
    {"yard", "YARD", "Industrial yard, two sites, three ways into each."},
    {"foundry", "FOUNDRY", "Furnace hall, two lanes, a walkway over the east side."},
};

const MapDefinition& fallbackMap() { return kMaps[0]; }

} // namespace

int mapCount() { return static_cast<int>(sizeof(kMaps) / sizeof(kMaps[0])); }

const MapDefinition& mapAt(int index) {
    if (index < 0 || index >= mapCount()) return fallbackMap();
    return kMaps[index];
}

int mapIndexOf(const std::string& id) {
    for (int index = 0; index < mapCount(); ++index) {
        if (id == kMaps[index].id) return index;
    }
    return -1;
}

glm::vec3 mapHighGround(const std::string& id) {
    if (id == "foundry") return glm::vec3(31.0f, 2.2f, -2.0f);
    return glm::vec3(3.8f, 2.4f, -8.5f);
}

const char* defaultMapId() { return kMaps[0].id; }

SpawnPoint buildMap(Scene& scene, GpuResources& resources, CollisionWorld& world,
                    const std::string& id, bool useAnisotropy, ArenaHandles* handles,
                    BombSites* sites, MapSpawns* spawns) {
    std::string wanted = id;
    if (mapIndexOf(wanted) < 0) {
        SF_WARN("Unknown map '%s'; using '%s'", wanted.c_str(), defaultMapId());
        wanted = defaultMapId();
    }

    BombSites built;
    SpawnPoint spawn;
    if (wanted == "foundry") {
        spawn = buildFoundryMap(scene, resources, world, useAnisotropy, handles, &built);
    } else {
        spawn = buildBombMap(scene, resources, world, useAnisotropy, handles, &built);
    }
    if (sites != nullptr) *sites = built;
    if (spawns != nullptr) {
        // Yard's slots are derived from its spawn point until a map supplies its
        // own: the attacking side lines up behind the player, the defending side
        // faces them from the other end.
        spawns->attacker = spawn;
        for (int slot = 0; slot < 5; ++slot) {
            const float offset = static_cast<float>(slot) * 1.4f;
            spawns->attackerSlots[slot] = spawn;
            spawns->attackerSlots[slot].feetPosition.x -= offset;
            spawns->defenderSlots[slot] = spawn;
            spawns->defenderSlots[slot].feetPosition.z -= 44.0f + offset;
            spawns->defenderSlots[slot].yawDegrees = 90.0f;
        }
    }
    return spawn;
}

} // namespace sf
