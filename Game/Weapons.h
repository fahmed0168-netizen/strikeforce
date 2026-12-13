#pragma once

#include <istream>
#include <string>
#include <vector>

#include "Audio/Audio.h"

namespace sf {

/// How a weapon fires.
enum class FireMode { Single, Auto, Burst };

const char* fireModeName(FireMode mode);

/// One data driven weapon definition, loaded from Assets/Data/weapons.wpn.
/// Every number is a fictional balance value for this game, not real weapon data.
struct WeaponDefinition {
    std::string id;
    std::string displayName;
    std::string category;
    float damage = 25.0f;
    float headshotMultiplier = 2.5f;
    float fireInterval = 0.12f;
    FireMode fireMode = FireMode::Single;
    /// Price in the buy menu. Zero means the weapon cannot be bought.
    int price = 0;
    int magazine = 30;
    int reserve = 90;
    float reloadTime = 2.0f;
    float spreadDegrees = 1.0f;
    float moveSpreadDegrees = 4.0f;
    float recoilDegrees = 1.0f;
    int pellets = 1;
    float range = 100.0f;
    float falloffStart = 20.0f;
    float falloffEnd = 60.0f;
    float falloffMin = 0.6f;
    float cost = 0.0f;

    /// Damage of one pellet after distance falloff.
    float damageAtDistance(float distance, bool headshot) const;
};

/// The sound a weapon fires with. One table, so the player and every bot agree
/// about what a shotgun sounds like.
SoundId weaponShotSound(const std::string& weaponId);

/// The weapon a bot carries when nothing has given it one: the numbers the bot
/// tests were written against. A match always sets a real weapon from the
/// database, so this is a test and fallback path, not a balance value.
WeaponDefinition fallbackBotWeapon();

/// Loads and owns the weapon table.
class WeaponDatabase {
public:
    bool loadFromFile(const std::string& path, std::string* error);
    /// Parses a weapon table from an open stream.
    bool loadFromStream(std::istream& stream, const std::string& source, std::string* error);
    /// Loads Assets/Data/weapons.wpn.
    bool loadDefault(std::string* error);

    const WeaponDefinition* find(const std::string& id) const;
    const std::vector<WeaponDefinition>& all() const { return m_weapons; }
    size_t size() const { return m_weapons.size(); }

private:
    std::vector<WeaponDefinition> m_weapons;
};

/// One shot the combat system has to resolve.
struct ShotRequest {
    bool fired = false;
    int pellets = 1;
    float spreadDegrees = 0.0f;
    float damage = 0.0f;
    float headshotMultiplier = 1.0f;
    float range = 0.0f;
    float falloffStart = 0.0f;
    float falloffEnd = 0.0f;
    float falloffMin = 1.0f;
    float recoilDegrees = 0.0f;
};

/// Runtime state for every owned weapon: ammo, cooldowns, reload and switching.
class Arsenal {
public:
    void reset(const WeaponDatabase& database);

    bool equipIndex(size_t index);
    bool equipById(const std::string& id);
    size_t equippedIndex() const { return m_equipped; }
    const WeaponDefinition& current() const;
    const WeaponDatabase* database() const { return m_database; }
    size_t weaponCount() const;

    int magazineAmmo() const;
    int reserveAmmo() const;
    bool reloading() const { return m_reloading; }
    float reloadProgress() const;

    /// Advances cooldowns. Call once per fixed step.
    void update(float deltaSeconds);

    /// Returns true when the trigger produces a shot this step. The caller
    /// resolves the shot against the world.
    bool updateTrigger(bool triggerHeld, bool triggerPressed, float horizontalSpeed,
                       ShotRequest* shot, bool* dryFire = nullptr);

    bool startReload();
    bool cycleWeapon(int direction);

    /// Refills a weapon's magazine and reserve, as buying it would.
    bool refillWeapon(const std::string& id);
    /// Does he own this weapon at all?
    bool hasWeapon(const std::string& id) const;
    /// Puts exactly this many rounds in a weapon's magazine, as picking one up
    /// off the ground does. Clamped to the magazine size.
    bool setMagazine(const std::string& id, int rounds);

    /// Deterministic spread direction inside the cone, used by tests.
    static float nextRandom(unsigned int* state);

private:
    struct Slot {
        WeaponDefinition definition;
        int magazine = 0;
        int reserve = 0;
    };

    Slot* currentSlot();
    const Slot* currentSlot() const;
    void finishReload();

    const WeaponDatabase* m_database = nullptr;
    std::vector<Slot> m_slots;
    size_t m_equipped = 0;
    float m_fireCooldown = 0.0f;
    float m_reloadTimer = 0.0f;
    bool m_reloading = false;
    int m_burstRemaining = 0;
    float m_burstTimer = 0.0f;
    unsigned int m_randomState = 0x2545F491u;
};

} // namespace sf
