#include "Weapons.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "Core/FileSystem.h"
#include "Core/Log.h"
#include "Resources/BuiltinAssets.h"

namespace sf {
namespace {

std::string trim(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

bool parseFireMode(const std::string& text, FireMode* mode) {
    if (text == "single") { *mode = FireMode::Single; return true; }
    if (text == "auto") { *mode = FireMode::Auto; return true; }
    if (text == "burst") { *mode = FireMode::Burst; return true; }
    return false;
}

} // namespace

const char* fireModeName(FireMode mode) {
    switch (mode) {
    case FireMode::Single: return "single";
    case FireMode::Auto: return "auto";
    case FireMode::Burst: return "burst";
    }
    return "single";
}

float WeaponDefinition::damageAtDistance(float distance, bool headshot) const {
    float multiplier = 1.0f;
    if (distance > falloffStart) {
        const float span = std::max(falloffEnd - falloffStart, 0.001f);
        const float t = std::clamp((distance - falloffStart) / span, 0.0f, 1.0f);
        multiplier = 1.0f + (falloffMin - 1.0f) * t;
    }
    return damage * multiplier * (headshot ? headshotMultiplier : 1.0f);
}

bool WeaponDatabase::loadFromFile(const std::string& path, std::string* error) {
    std::ifstream file(path);
    if (!file.is_open()) {
        if (error) *error = "Could not open weapon data file: " + path;
        return false;
    }
    return loadFromStream(file, path, error);
}

bool WeaponDatabase::loadFromStream(std::istream& file, const std::string& source,
                                    std::string* error) {
    m_weapons.clear();
    WeaponDefinition current;
    bool inWeapon = false;
    std::string line;
    int lineNumber = 0;
    while (std::getline(file, line)) {
        ++lineNumber;
        const size_t comment = line.find('#');
        if (comment != std::string::npos) line = line.substr(0, comment);
        line = trim(line);
        if (line.empty()) continue;

        std::istringstream stream(line);
        std::string key;
        stream >> key;
        if (key == "weapon") {
            if (inWeapon) m_weapons.push_back(current);
            current = WeaponDefinition();
            stream >> current.id;
            inWeapon = true;
            continue;
        }
        if (!inWeapon) continue;

        if (key == "name") {
            std::string rest;
            std::getline(stream, rest);
            current.displayName = trim(rest);
        } else if (key == "category") {
            stream >> current.category;
        } else if (key == "fire_mode") {
            std::string value;
            stream >> value;
            if (!parseFireMode(value, &current.fireMode)) {
                if (error) {
                    *error = "Unknown fire mode '" + value + "' on line " +
                             std::to_string(lineNumber);
                }
                return false;
            }
        } else if (key == "damage") stream >> current.damage;
        else if (key == "headshot") stream >> current.headshotMultiplier;
        else if (key == "fire_interval") stream >> current.fireInterval;
        else if (key == "price") stream >> current.price;
        else if (key == "magazine") stream >> current.magazine;
        else if (key == "reserve") stream >> current.reserve;
        else if (key == "reload") stream >> current.reloadTime;
        else if (key == "spread") stream >> current.spreadDegrees;
        else if (key == "move_spread") stream >> current.moveSpreadDegrees;
        else if (key == "recoil") stream >> current.recoilDegrees;
        else if (key == "pellets") stream >> current.pellets;
        else if (key == "range") stream >> current.range;
        else if (key == "falloff_start") stream >> current.falloffStart;
        else if (key == "falloff_end") stream >> current.falloffEnd;
        else if (key == "falloff_min") stream >> current.falloffMin;
        else if (key == "cost") {
            // Retired duplicate of price. Older weapon files still carry it, so
            // the key is read and dropped rather than rejected.
            float retiredCost = 0.0f;
            stream >> retiredCost;
        }
    }
    if (inWeapon) m_weapons.push_back(current);

    if (m_weapons.empty()) {
        if (error) *error = "Weapon data contained no weapons: " + source;
        return false;
    }
    SF_INFO("Loaded %zu weapons from %s", m_weapons.size(), source.c_str());
    return true;
}

bool WeaponDatabase::loadDefault(std::string* error) {
    // A file next to the exe wins, so the data stays editable, but the copy
    // baked into the executable is always there to fall back on.
    const std::string path = fsutil::assetPath("Data/weapons.wpn");
    if (loadFromFile(path, nullptr)) return true;
    const char* baked = builtin::weaponData();
    const int bytes = builtin::weaponDataSize();
    if (!baked || bytes <= 0) {
        if (error) *error = "no weapon data file at " + path + " and no baked copy";
        return false;
    }
    std::istringstream stream(std::string(baked, static_cast<std::size_t>(bytes)));
    return loadFromStream(stream, "the copy baked into the executable", error);
}

const WeaponDefinition* WeaponDatabase::find(const std::string& id) const {
    for (const WeaponDefinition& weapon : m_weapons) {
        if (weapon.id == id) return &weapon;
    }
    return nullptr;
}

void Arsenal::reset(const WeaponDatabase& database) {
    m_database = &database;
    m_slots.clear();
    for (const WeaponDefinition& definition : database.all()) {
        Slot slot;
        slot.definition = definition;
        slot.magazine = definition.magazine;
        slot.reserve = definition.reserve;
        m_slots.push_back(slot);
    }
    m_equipped = 0;
    m_fireCooldown = 0.0f;
    m_reloadTimer = 0.0f;
    m_reloading = false;
    m_burstRemaining = 0;
}

size_t Arsenal::weaponCount() const { return m_slots.size(); }

Arsenal::Slot* Arsenal::currentSlot() {
    return m_equipped < m_slots.size() ? &m_slots[m_equipped] : nullptr;
}

const Arsenal::Slot* Arsenal::currentSlot() const {
    return m_equipped < m_slots.size() ? &m_slots[m_equipped] : nullptr;
}

const WeaponDefinition& Arsenal::current() const {
    static const WeaponDefinition fallback;
    const Slot* slot = currentSlot();
    return slot ? slot->definition : fallback;
}

bool Arsenal::equipIndex(size_t index) {
    if (index >= m_slots.size()) return false;
    if (index == m_equipped) return false;
    m_equipped = index;
    m_reloading = false;
    m_reloadTimer = 0.0f;
    m_burstRemaining = 0;
    m_fireCooldown = std::max(m_fireCooldown, 0.35f); // switching takes a moment
    return true;
}

bool Arsenal::equipById(const std::string& id) {
    for (size_t i = 0; i < m_slots.size(); ++i) {
        if (m_slots[i].definition.id == id) return equipIndex(i);
    }
    return false;
}

bool Arsenal::refillWeapon(const std::string& id) {
    for (Slot& slot : m_slots) {
        if (slot.definition.id != id) continue;
        slot.magazine = slot.definition.magazine;
        slot.reserve = slot.definition.reserve;
        return true;
    }
    return false;
}

bool Arsenal::hasWeapon(const std::string& id) const {
    for (const Slot& slot : m_slots) {
        if (slot.definition.id == id) return true;
    }
    return false;
}

bool Arsenal::setMagazine(const std::string& id, int rounds) {
    for (Slot& slot : m_slots) {
        if (slot.definition.id != id) continue;
        slot.magazine = std::max(0, std::min(rounds, slot.definition.magazine));
        return true;
    }
    return false;
}

bool Arsenal::cycleWeapon(int direction) {
    if (m_slots.empty()) return false;
    const int count = static_cast<int>(m_slots.size());
    int index = static_cast<int>(m_equipped) + direction;
    index = ((index % count) + count) % count;
    return equipIndex(static_cast<size_t>(index));
}

int Arsenal::magazineAmmo() const {
    const Slot* slot = currentSlot();
    return slot ? slot->magazine : 0;
}

int Arsenal::reserveAmmo() const {
    const Slot* slot = currentSlot();
    return slot ? slot->reserve : 0;
}

float Arsenal::reloadProgress() const {
    const Slot* slot = currentSlot();
    if (!m_reloading || !slot || slot->definition.reloadTime <= 0.0f) return 0.0f;
    return std::clamp(1.0f - m_reloadTimer / slot->definition.reloadTime, 0.0f, 1.0f);
}

void Arsenal::update(float deltaSeconds) {
    if (m_fireCooldown > 0.0f) m_fireCooldown = std::max(0.0f, m_fireCooldown - deltaSeconds);
    if (m_reloading) {
        m_reloadTimer -= deltaSeconds;
        if (m_reloadTimer <= 0.0f) finishReload();
    }
    if (m_burstRemaining > 0) {
        m_burstTimer -= deltaSeconds;
    }
}

void Arsenal::finishReload() {
    Slot* slot = currentSlot();
    m_reloading = false;
    m_reloadTimer = 0.0f;
    if (!slot) return;
    const int missing = slot->definition.magazine - slot->magazine;
    const int moved = std::min(missing, slot->reserve);
    slot->magazine += moved;
    slot->reserve -= moved;
}

bool Arsenal::startReload() {
    Slot* slot = currentSlot();
    if (!slot || m_reloading) return false;
    if (slot->definition.category == "melee") return false;
    if (slot->magazine >= slot->definition.magazine) return false;
    if (slot->reserve <= 0) return false;
    m_reloading = true;
    m_reloadTimer = slot->definition.reloadTime;
    m_burstRemaining = 0;
    return true;
}

float Arsenal::nextRandom(unsigned int* state) {
    // xorshift32, deterministic across platforms for the tests.
    unsigned int x = *state ? *state : 0x1234567u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return static_cast<float>(x & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

bool Arsenal::updateTrigger(bool triggerHeld, bool triggerPressed, float horizontalSpeed,
                            ShotRequest* shot, bool* dryFire) {
    if (dryFire) *dryFire = false;
    Slot* slot = currentSlot();
    if (!slot || !shot) return false;
    const WeaponDefinition& weapon = slot->definition;
    const bool melee = weapon.category == "melee";

    if (m_reloading) return false;
    if (m_fireCooldown > 0.0f) return false;

    bool wantsShot = false;
    if (weapon.fireMode == FireMode::Auto) {
        wantsShot = triggerHeld;
    } else if (weapon.fireMode == FireMode::Burst) {
        if (m_burstRemaining > 0 && m_burstTimer <= 0.0f) {
            wantsShot = true;
        } else if (triggerPressed) {
            m_burstRemaining = 3;
            wantsShot = true;
        }
    } else {
        wantsShot = triggerPressed;
    }
    if (!wantsShot) return false;
    if (!melee && slot->magazine <= 0) {
        // Dry fire: no shot, and the caller can decide to auto-reload.
        m_fireCooldown = 0.25f;
        if (dryFire) *dryFire = true;
        return false;
    }

    if (!melee) --slot->magazine;
    m_fireCooldown = weapon.fireInterval;
    if (weapon.fireMode == FireMode::Burst) {
        --m_burstRemaining;
        m_burstTimer = weapon.fireInterval;
        if (m_burstRemaining < 0) m_burstRemaining = 0;
    }

    const float speedFraction = std::clamp(horizontalSpeed / 7.6f, 0.0f, 1.0f);
    shot->fired = true;
    shot->pellets = std::max(1, weapon.pellets);
    shot->spreadDegrees = weapon.spreadDegrees + weapon.moveSpreadDegrees * speedFraction;
    shot->damage = weapon.damage;
    shot->headshotMultiplier = weapon.headshotMultiplier;
    shot->range = weapon.range;
    shot->falloffStart = weapon.falloffStart;
    shot->falloffEnd = weapon.falloffEnd;
    shot->falloffMin = weapon.falloffMin;
    shot->recoilDegrees = weapon.recoilDegrees;
    return true;
}

SoundId weaponShotSound(const std::string& weaponId) {
    if (weaponId == "pistol") return SoundId::PistolShot;
    if (weaponId == "smg") return SoundId::SmgShot;
    if (weaponId == "shotgun") return SoundId::ShotgunShot;
    if (weaponId == "sniper") return SoundId::SniperShot;
    if (weaponId == "machinegun") return SoundId::MachineGunShot;
    if (weaponId == "knife") return SoundId::KnifeSwing;
    return SoundId::RifleShot;
}

WeaponDefinition fallbackBotWeapon() {
    WeaponDefinition weapon;
    weapon.id = "rifle";
    weapon.displayName = "VK-74 RIFLE";
    weapon.category = "assault_rifle";
    weapon.damage = 9.0f;
    weapon.headshotMultiplier = 1.0f;
    weapon.fireInterval = 0.22f;
    weapon.magazine = 30;
    weapon.reserve = 90;
    weapon.reloadTime = 2.2f;
    weapon.range = 90.0f;
    weapon.spreadDegrees = 0.0f;
    weapon.falloffStart = 90.0f;
    weapon.falloffEnd = 90.0f;
    weapon.falloffMin = 1.0f;
    weapon.pellets = 1;
    return weapon;
}

} // namespace sf
