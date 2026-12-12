#pragma once

#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "AI/NavMesh.h"
#include "Physics/Collision.h"

namespace sf {

enum class BotState { Idle, Patrol, Engage, Search, Reload, Dead };

const char* botStateName(BotState state);

/// Everything a bot is allowed to know about the player this step. The bot does
/// its own perception (line of sight, field of view, hearing) from these facts,
/// so what it reacts to is always something the player could have hidden from.
struct BotWorldView {
    glm::vec3 playerFeet{0.0f};
    glm::vec3 playerEye{0.0f};
    bool playerAlive = true;
    /// The player made a noise the bots could hear (a shot, a sprint).
    bool playerNoise = false;
    glm::vec3 playerNoisePosition{0.0f};
};

/// One shot a bot wants to take. The caller resolves it against the collision
/// world and the player capsule, so bots and the player go through the same
/// hitscan rules and damage is consistent in both directions.
struct BotShot {
    glm::vec3 origin{0.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};
    float damage = 14.0f;
    float range = 90.0f;
};

struct BotConfig {
    float maxHealth = 100.0f;
    float moveSpeed = 4.2f;
    float eyeHeight = 1.62f;
    float bodyRadius = 0.35f;
    float bodyHeight = 1.80f;
    float viewDistance = 70.0f;
    float fieldOfViewDegrees = 130.0f;
    float reactionTime = 0.45f;
    float fireInterval = 0.22f;
    float damagePerShot = 9.0f;
    float accuracyDegrees = 2.6f;
    int magazineSize = 30;
    float reloadTime = 2.2f;
    float respawnTime = 4.0f;
    float hearingRadius = 28.0f;
    float loseSightTime = 1.4f;
    float repathInterval = 0.45f;
    /// Distance the bot tries to keep from the player while shooting.
    float preferredRange = 14.0f;
    float turnRateDegrees = 260.0f;
};

/// One enemy. Pure logic: no OpenGL, no scene, so the whole thing runs in the
/// unit tests at full speed.
class Bot {
public:
    void configure(const BotConfig& config) { m_config = config; }
    const BotConfig& config() const { return m_config; }

    void spawn(const glm::vec3& feet, float yawDegrees);

    /// Offsets this bot's repath timer so a group of bots does not run the path
    /// search on the same simulation step.
    void setRepathPhase(float seconds) { m_repathTimer = seconds; }

    void update(float deltaSeconds, const NavMesh& nav, const CollisionWorld& world,
                const BotWorldView& view, std::vector<BotShot>* shots);

    /// Returns true when the damage killed the bot.
    bool applyDamage(float amount);

    CapsuleShape capsule() const;
    glm::vec3 eyePosition() const;
    glm::vec3 feetPosition() const { return m_feet; }
    glm::vec3 velocity() const { return m_velocity; }
    glm::vec3 forward() const;
    float yawDegrees() const { return m_yawDegrees; }
    float pitchDegrees() const { return m_pitchDegrees; }
    float health() const { return m_health; }
    bool alive() const { return m_state != BotState::Dead; }
    BotState state() const { return m_state; }
    bool canSeePlayer() const { return m_canSeePlayer; }
    float distanceToPlayer() const { return m_distanceToPlayer; }
    int magazineAmmo() const { return m_magazine; }
    int shotsFired() const { return m_shotsFired; }
    int hitsLanded() const { return m_hitsLanded; }
    void noteHitLanded() { ++m_hitsLanded; }
    float respawnTimer() const { return m_respawnTimer; }
    std::size_t pathPointCount() const { return m_path.size(); }
    const glm::vec3& lastKnownPlayerPosition() const { return m_lastKnownPlayerPosition; }

private:
    void updatePerception(const NavMesh& nav, const CollisionWorld& world,
                          const BotWorldView& view);
    void updateState(float deltaSeconds, const NavMesh& nav, const CollisionWorld& world,
                     const BotWorldView& view);
    void updateMovement(float deltaSeconds, const CollisionWorld& world);
    void updateWeapon(float deltaSeconds, const BotWorldView& view, std::vector<BotShot>* shots);
    void setDestination(const NavMesh& nav, const glm::vec3& destination, bool forceRepath);
    bool withinFov(const glm::vec3& target) const;
    float nextRandom();

    BotConfig m_config;
    BotState m_state = BotState::Idle;
    glm::vec3 m_spawnFeet{0.0f};
    glm::vec3 m_feet{0.0f};
    glm::vec3 m_velocity{0.0f};
    float m_yawDegrees = 0.0f;
    float m_pitchDegrees = 0.0f;
    float m_health = 100.0f;
    bool m_grounded = false;

    bool m_canSeePlayer = false;
    float m_distanceToPlayer = 0.0f;
    float m_timeSinceSeen = 999.0f;
    bool m_hasTarget = false;
    glm::vec3 m_lastKnownPlayerPosition{0.0f};

    std::vector<glm::vec3> m_path;
    std::size_t m_pathIndex = 0;
    glm::vec3 m_destination{0.0f};
    bool m_hasDestination = false;
    float m_repathTimer = 0.0f;
    float m_idleTimer = 0.0f;

    float m_reactionTimer = 0.0f;
    float m_fireCooldown = 0.0f;
    int m_magazine = 30;
    float m_reloadTimer = 0.0f;
    float m_respawnTimer = 0.0f;
    int m_shotsFired = 0;
    int m_hitsLanded = 0;
    unsigned int m_randomState = 0x1234567u;
};

} // namespace sf
