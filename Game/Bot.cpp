#include "Game/Bot.h"

#include <algorithm>
#include <cmath>

#include "Core/Log.h"
#include "Core/Math.h"

namespace sf {
namespace {

constexpr float kGravity = -20.0f;
constexpr float kStepHeight = 0.45f;
constexpr float kWalkableNormalY = 0.7f;
constexpr float kArriveDistance = 0.7f;

float wrapDegrees(float degrees) {
    degrees = std::fmod(degrees, 360.0f);
    if (degrees > 180.0f) degrees -= 360.0f;
    if (degrees < -180.0f) degrees += 360.0f;
    return degrees;
}

float turnToward(float current, float target, float maxStep) {
    const float difference = wrapDegrees(target - current);
    if (std::fabs(difference) <= maxStep) return wrapDegrees(target);
    return wrapDegrees(current + (difference > 0.0f ? maxStep : -maxStep));
}

} // namespace

const char* botStateName(BotState state) {
    switch (state) {
        case BotState::Idle: return "IDLE";
        case BotState::Patrol: return "PATROL";
        case BotState::Engage: return "ENGAGE";
        case BotState::Search: return "SEARCH";
        case BotState::Reload: return "RELOAD";
        case BotState::Dead: return "DEAD";
    }
    return "UNKNOWN";
}

void Bot::spawn(const glm::vec3& feet, float yawDegrees) {
    m_spawnFeet = feet;
    m_feet = feet;
    m_velocity = glm::vec3(0.0f);
    m_yawDegrees = yawDegrees;
    m_pitchDegrees = 0.0f;
    m_health = m_config.maxHealth;
    m_state = BotState::Patrol;
    m_grounded = true;
    m_canSeePlayer = false;
    m_timeSinceSeen = 999.0f;
    m_hasTarget = false;
    m_path.clear();
    m_pathIndex = 0;
    m_hasDestination = false;
    m_repathTimer = 0.0f;
    m_idleTimer = 0.0f;
    m_reactionTimer = 0.0f;
    m_fireCooldown = 0.0f;
    m_magazine = m_config.magazineSize;
    m_reloadTimer = 0.0f;
    m_respawnTimer = 0.0f;
}

CapsuleShape Bot::capsule() const {
    CapsuleShape shape;
    shape.radius = m_config.bodyRadius;
    shape.height = m_config.bodyHeight;
    return shape;
}

glm::vec3 Bot::eyePosition() const {
    return m_feet + glm::vec3(0.0f, m_config.eyeHeight, 0.0f);
}

glm::vec3 Bot::forward() const {
    const float yaw = radiansf(m_yawDegrees);
    const float pitch = radiansf(m_pitchDegrees);
    return glm::vec3(std::cos(yaw) * std::cos(pitch), std::sin(pitch),
                     std::sin(yaw) * std::cos(pitch));
}

float Bot::nextRandom() {
    m_randomState = m_randomState * 1664525u + 1013904223u;
    return static_cast<float>(m_randomState >> 8) / static_cast<float>(1u << 24);
}

bool Bot::applyDamage(float amount) {
    if (m_state == BotState::Dead) return false;
    m_health -= amount;
    if (m_health > 0.0f) return false;
    m_health = 0.0f;
    m_state = BotState::Dead;
    m_respawnTimer = m_config.respawnTime;
    m_path.clear();
    m_pathIndex = 0;
    m_hasDestination = false;
    return true;
}

bool Bot::withinFov(const glm::vec3& target) const {
    const glm::vec3 toTarget = target - eyePosition();
    const float distance = glm::length(toTarget);
    if (distance < 1e-4f) return true;
    if (distance <= 4.0f) return true; // something that close is noticed anyway
    const glm::vec3 direction = toTarget / distance;
    const float flat = std::sqrt(direction.x * direction.x + direction.z * direction.z);
    if (flat < 1e-4f) return true;
    const glm::vec3 flatDirection(direction.x / flat, 0.0f, direction.z / flat);
    const glm::vec3 facing(std::cos(radiansf(m_yawDegrees)), 0.0f, std::sin(radiansf(m_yawDegrees)));
    const float dot = glm::dot(flatDirection, facing);
    return dot >= std::cos(radiansf(m_config.fieldOfViewDegrees * 0.5f));
}

void Bot::updatePerception(const NavMesh& nav, const CollisionWorld& world,
                           const BotWorldView& view) {
    m_canSeePlayer = false;
    m_distanceToPlayer = glm::length(view.playerFeet - m_feet);

    if (view.playerAlive && m_state != BotState::Dead) {
        if (m_distanceToPlayer <= m_config.viewDistance && withinFov(view.playerEye)) {
            RayHit hit;
            const glm::vec3 origin = eyePosition();
            const glm::vec3 toEye = view.playerEye - origin;
            const float distance = glm::length(toEye);
            const bool blocked =
                distance > 1e-4f && world.raycast(origin, toEye / distance, distance, &hit);
            m_canSeePlayer = !blocked;
        }
        if (m_canSeePlayer) {
            m_lastKnownPlayerPosition = view.playerFeet;
            m_hasTarget = true;
            m_timeSinceSeen = 0.0f;
        } else if (view.playerNoise &&
                   glm::length(view.playerNoisePosition - m_feet) <= m_config.hearingRadius) {
            // Hearing is coarser than sight: it updates where the bot thinks the
            // player is but does not let the bot shoot at them.
            m_lastKnownPlayerPosition = view.playerNoisePosition;
            m_hasTarget = true;
        }
    }
    (void)nav;
}

void Bot::setDestination(const NavMesh& nav, const glm::vec3& destination, bool forceRepath) {
    const bool moved = glm::length(destination - m_destination) > 1.0f;
    m_destination = destination;
    m_hasDestination = true;
    if (forceRepath || moved || m_path.empty()) {
        m_path.clear();
        m_pathIndex = 0;
        nav.findPath(m_feet, destination, &m_path);
        m_repathTimer = m_config.repathInterval;
    }
}

void Bot::updateState(float deltaSeconds, const NavMesh& nav, const CollisionWorld& world,
                      const BotWorldView& view) {
    m_timeSinceSeen += deltaSeconds;
    m_repathTimer -= deltaSeconds;

    if (m_state == BotState::Dead) {
        m_respawnTimer -= deltaSeconds;
        if (m_respawnTimer <= 0.0f) spawn(m_spawnFeet, m_yawDegrees);
        return;
    }

    if (m_magazine <= 0 && m_state != BotState::Reload) {
        m_state = BotState::Reload;
        m_reloadTimer = m_config.reloadTime;
    }

    switch (m_state) {
        case BotState::Reload: {
            m_reloadTimer -= deltaSeconds;
            if (m_reloadTimer <= 0.0f) {
                m_magazine = m_config.magazineSize;
                m_state = m_canSeePlayer ? BotState::Engage : BotState::Patrol;
            }
            break;
        }
        case BotState::Engage: {
            if (!m_canSeePlayer && m_timeSinceSeen > m_config.loseSightTime) {
                m_state = m_hasTarget ? BotState::Search : BotState::Patrol;
                m_idleTimer = 0.0f;
                break;
            }
            // Close the distance when far, back off when too close.
            if (m_distanceToPlayer > m_config.preferredRange + 6.0f) {
                if (m_repathTimer <= 0.0f) setDestination(nav, view.playerFeet, false);
            } else if (m_distanceToPlayer < m_config.preferredRange - 6.0f) {
                const glm::vec3 away = m_feet - (view.playerFeet - m_feet);
                if (m_repathTimer <= 0.0f) setDestination(nav, nav.nearestWalkable(away), false);
            } else {
                m_hasDestination = false;
                m_path.clear();
                m_pathIndex = 0;
            }
            break;
        }
        case BotState::Search: {
            if (m_canSeePlayer) {
                m_state = BotState::Engage;
                break;
            }
            if (m_repathTimer <= 0.0f) setDestination(nav, m_lastKnownPlayerPosition, false);
            const bool arrived =
                glm::length(m_lastKnownPlayerPosition - m_feet) < 2.0f ||
                (m_path.empty() && !m_hasDestination);
            if (arrived) {
                m_idleTimer += deltaSeconds;
                if (m_idleTimer > 1.5f) {
                    m_state = BotState::Patrol;
                    m_idleTimer = 0.0f;
                    m_hasTarget = false;
                }
            }
            break;
        }
        case BotState::Patrol:
        default: {
            if (m_canSeePlayer) {
                m_state = BotState::Engage;
                break;
            }
            if (!m_hasDestination || m_path.empty()) {
                m_idleTimer += deltaSeconds;
                if (m_idleTimer > 0.4f) {
                    m_idleTimer = 0.0f;
                    setDestination(nav, nav.randomWalkablePoint(&m_randomState), true);
                }
            }
            break;
        }
    }
    (void)world;
}

void Bot::updateMovement(float deltaSeconds, const CollisionWorld& world) {
    glm::vec3 desired(0.0f);
    const bool wantsToWalk =
        (m_state == BotState::Patrol || m_state == BotState::Search ||
         (m_state == BotState::Engage && m_hasDestination)) &&
        m_pathIndex < m_path.size();
    if (wantsToWalk) {
        glm::vec3 target = m_path[m_pathIndex];
        glm::vec3 toTarget = target - m_feet;
        toTarget.y = 0.0f;
        float distance = glm::length(toTarget);
        while (distance < kArriveDistance && m_pathIndex + 1 < m_path.size()) {
            ++m_pathIndex;
            target = m_path[m_pathIndex];
            toTarget = target - m_feet;
            toTarget.y = 0.0f;
            distance = glm::length(toTarget);
        }
        if (distance < kArriveDistance && m_pathIndex + 1 >= m_path.size()) {
            m_path.clear();
            m_pathIndex = 0;
            m_hasDestination = false;
        } else if (distance > 1e-4f) {
            desired = toTarget / distance;
        }
    }

    // Face the way the bot walks, unless it is busy aiming at the player.
    if (m_state != BotState::Engage && m_state != BotState::Reload) {
        if (glm::length(desired) > 0.01f) {
            const float targetYaw = std::atan2(desired.z, desired.x) * 180.0f / 3.14159265358979f;
            m_yawDegrees = turnToward(m_yawDegrees, targetYaw, m_config.turnRateDegrees * deltaSeconds);
        }
    }

    const glm::vec3 horizontal = desired * m_config.moveSpeed;
    m_velocity.x = horizontal.x;
    m_velocity.z = horizontal.z;
    m_velocity.y += kGravity * deltaSeconds;
    if (m_grounded && m_velocity.y < 0.0f) m_velocity.y = 0.0f;

    const MoveResult result = world.move(m_feet, capsule(), m_velocity * deltaSeconds, kStepHeight,
                                         kWalkableNormalY);
    m_feet = result.position;
    m_grounded = result.grounded;
    if (m_grounded && m_velocity.y < 0.0f) m_velocity.y = 0.0f;
    if (result.hitCeiling && m_velocity.y > 0.0f) m_velocity.y = 0.0f;
}

void Bot::updateWeapon(float deltaSeconds, const BotWorldView& view, std::vector<BotShot>* shots) {
    if (m_fireCooldown > 0.0f) m_fireCooldown -= deltaSeconds;
    if (m_state == BotState::Dead) return;

    const glm::vec3 eye = eyePosition();
    const glm::vec3 toPlayer = view.playerEye - eye;
    const float distance = glm::length(toPlayer);
    if (distance > 1e-4f) {
        const float targetYaw = std::atan2(toPlayer.z, toPlayer.x) * 180.0f / 3.14159265358979f;
        const float targetPitch =
            std::asin(std::clamp(toPlayer.y / distance, -1.0f, 1.0f)) * 180.0f / 3.14159265358979f;
        m_yawDegrees = turnToward(m_yawDegrees, targetYaw, m_config.turnRateDegrees * deltaSeconds);
        m_pitchDegrees = turnToward(m_pitchDegrees, targetPitch,
                                    m_config.turnRateDegrees * deltaSeconds);
    }

    if (m_state != BotState::Engage) {
        m_reactionTimer = m_config.reactionTime;
        return;
    }
    if (!m_canSeePlayer) return;

    if (m_reactionTimer > 0.0f) {
        m_reactionTimer -= deltaSeconds;
        return;
    }
    if (m_fireCooldown > 0.0f || m_magazine <= 0) return;

    // Fire inside a small cone around the aim point: the bot is good but not a
    // machine, and the spread keeps a bot from being a guaranteed hit.
    const float spread = radiansf(m_config.accuracyDegrees);
    const float yawOffset = (nextRandom() * 2.0f - 1.0f) * spread;
    const float pitchOffset = (nextRandom() * 2.0f - 1.0f) * spread;
    glm::vec3 direction = forward();
    direction.x += std::cos(radiansf(m_yawDegrees) + 3.14159265358979f * 0.5f) * yawOffset;
    direction.z += std::sin(radiansf(m_yawDegrees) + 3.14159265358979f * 0.5f) * yawOffset;
    direction.y += pitchOffset;
    direction = glm::normalize(direction);

    if (shots) {
        BotShot shot;
        shot.origin = eye;
        shot.direction = direction;
        shot.damage = m_config.damagePerShot;
        shot.range = m_config.viewDistance;
        shots->push_back(shot);
    }
    --m_magazine;
    ++m_shotsFired;
    m_fireCooldown = m_config.fireInterval;
}

void Bot::update(float deltaSeconds, const NavMesh& nav, const CollisionWorld& world,
                 const BotWorldView& view, std::vector<BotShot>* shots) {
    updatePerception(nav, world, view);
    updateState(deltaSeconds, nav, world, view);
    if (m_state == BotState::Dead) {
        updateMovement(deltaSeconds, world);
        return;
    }
    updateWeapon(deltaSeconds, view, shots);
    updateMovement(deltaSeconds, world);
}

} // namespace sf
