#include "CombatSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Core/Log.h"

namespace sf {
namespace {

constexpr float kBodyHalfWidth = 0.30f;
constexpr float kBodyHeight = 1.50f;
constexpr float kHeadSize = 0.34f;
constexpr float kHeadCenterY = 1.62f;
constexpr float kRespawnSeconds = 4.0f;

/// Ray against a single axis aligned box.
bool rayBox(const glm::vec3& origin, const glm::vec3& direction, const Aabb& box, float maxDistance,
            float* outDistance) {
    float tMin = 0.0f;
    float tMax = maxDistance;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::fabs(direction[axis]) < 1e-8f) {
            if (origin[axis] < box.min[axis] || origin[axis] > box.max[axis]) return false;
            continue;
        }
        float t1 = (box.min[axis] - origin[axis]) / direction[axis];
        float t2 = (box.max[axis] - origin[axis]) / direction[axis];
        if (t1 > t2) std::swap(t1, t2);
        tMin = std::max(tMin, t1);
        tMax = std::min(tMax, t2);
        if (tMin > tMax) return false;
    }
    if (outDistance) *outDistance = tMin;
    return true;
}

} // namespace

Aabb TestTarget::bodyBox() const {
    Aabb box;
    box.min = feetPosition + glm::vec3(-kBodyHalfWidth, 0.0f, -kBodyHalfWidth);
    box.max = feetPosition + glm::vec3(kBodyHalfWidth, kBodyHeight, kBodyHalfWidth);
    return box;
}

Aabb TestTarget::headBox() const {
    Aabb box;
    const float half = kHeadSize * 0.5f;
    box.min = feetPosition + glm::vec3(-half, kHeadCenterY - half, -half);
    box.max = feetPosition + glm::vec3(half, kHeadCenterY + half, half);
    return box;
}

glm::vec3 CombatSystem::muzzleOffsetFromEye() { return glm::vec3(0.18f, -0.12f, 0.0f); }

void CombatSystem::registerExternalHit(float damage, bool killed, const std::string& label) {
    ++m_hits;
    m_totalDamage += damage;
    m_hitMarker = 0.16f;
    m_lastHitHeadshot = false;
    if (!killed) return;
    ++m_kills;
    char entry[96];
    std::snprintf(entry, sizeof(entry), "YOU  >  %s", label.c_str());
    m_killFeed.push_back(entry);
    if (m_killFeed.size() > 6) m_killFeed.erase(m_killFeed.begin());
}

void CombatSystem::buildTargets(Scene& scene, uint32_t boxMesh, uint32_t targetMaterial,
                               const std::vector<glm::vec3>& positions) {
    m_targets.clear();
    for (size_t i = 0; i < positions.size(); ++i) {
        TestTarget target;
        target.feetPosition = positions[i];
        target.yawDegrees = 0.0f;

        char name[64];
        std::snprintf(name, sizeof(name), "target-body-%zu", i);
        target.bodyEntity = scene.createEntity(name);
        Entity& body = scene.entity(target.bodyEntity);
        body.transform.position = positions[i] + glm::vec3(0.0f, kBodyHeight * 0.5f, 0.0f);
        body.transform.scale = glm::vec3(kBodyHalfWidth * 2.0f, kBodyHeight, kBodyHalfWidth * 2.0f);
        scene.setMesh(target.bodyEntity, boxMesh, targetMaterial, true);
        body.worldBoundsCenter = body.transform.position;
        body.worldBoundsRadius = 1.0f;

        std::snprintf(name, sizeof(name), "target-head-%zu", i);
        target.headEntity = scene.createEntity(name);
        Entity& head = scene.entity(target.headEntity);
        head.transform.position = positions[i] + glm::vec3(0.0f, kHeadCenterY, 0.0f);
        head.transform.scale = glm::vec3(kHeadSize);
        scene.setMesh(target.headEntity, boxMesh, targetMaterial, true);
        head.worldBoundsCenter = head.transform.position;
        head.worldBoundsRadius = 0.4f;

        m_targets.push_back(target);
    }
    SF_INFO("Combat: %zu practice targets placed", m_targets.size());
}

void CombatSystem::update(float deltaSeconds, Scene& scene) {
    if (m_hitMarker > 0.0f) m_hitMarker = std::max(0.0f, m_hitMarker - deltaSeconds);
    for (TestTarget& target : m_targets) {
        if (target.hitFlash > 0.0f) target.hitFlash = std::max(0.0f, target.hitFlash - deltaSeconds);
        if (!target.alive) {
            target.respawnTimer -= deltaSeconds;
            if (target.respawnTimer <= 0.0f) {
                target.alive = true;
                target.health = target.maxHealth;
                if (target.bodyEntity != kInvalidEntity) {
                    scene.entity(target.bodyEntity).renderer.visible = true;
                }
                if (target.headEntity != kInvalidEntity) {
                    scene.entity(target.headEntity).renderer.visible = true;
                }
            }
        }
    }
}

float CombatSystem::randomSigned(unsigned int* state) {
    const float value = Arsenal::nextRandom(state);
    return value * 2.0f - 1.0f;
}

int CombatSystem::aliveTargetCount() const {
    int count = 0;
    for (const TestTarget& target : m_targets) {
        if (target.alive) ++count;
    }
    return count;
}

ShotOutcome CombatSystem::resolveShot(const ShotRequest& shot, const glm::vec3& origin,
                                     const glm::vec3& direction, const CollisionWorld& world,
                                     LineRenderer* lines) {
    ShotOutcome outcome;
    if (!shot.fired) return outcome;
    outcome.fired = true;
    ++m_shotsFired;

    const glm::vec3 forward = glm::normalize(direction);
    // Build a stable basis for the spread cone.
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 up = glm::normalize(glm::cross(right, forward));
    const float spreadRadians = shot.spreadDegrees * 3.14159265f / 180.0f;

    for (int pellet = 0; pellet < std::max(1, shot.pellets); ++pellet) {
        const float offsetX = randomSigned(&m_randomState) * spreadRadians;
        const float offsetY = randomSigned(&m_randomState) * spreadRadians;
        const glm::vec3 pelletDirection =
            glm::normalize(forward + right * std::tan(offsetX) + up * std::tan(offsetY));

        float nearestTargetDistance = shot.range;
        int hitTargetIndex = -1;
        bool headshot = false;

        for (size_t i = 0; i < m_targets.size(); ++i) {
            const TestTarget& target = m_targets[i];
            if (!target.alive) continue;
            float distance = 0.0f;
            if (rayBox(origin, pelletDirection, target.headBox(), nearestTargetDistance,
                       &distance)) {
                nearestTargetDistance = distance;
                hitTargetIndex = static_cast<int>(i);
                headshot = true;
            }
            if (rayBox(origin, pelletDirection, target.bodyBox(), nearestTargetDistance,
                       &distance)) {
                nearestTargetDistance = distance;
                hitTargetIndex = static_cast<int>(i);
                headshot = false;
            }
        }

        RayHit worldHit;
        const bool worldBlocked = world.raycast(origin, pelletDirection, shot.range, &worldHit);
        if (worldBlocked && worldHit.distance < nearestTargetDistance) {
            hitTargetIndex = -1;
            outcome.impactPoint = worldHit.point;
            if (lines) {
                lines->addCross(worldHit.point, worldHit.normal, 0.06f,
                                glm::vec4(0.9f, 0.85f, 0.6f, 0.9f));
                lines->addLine(origin, worldHit.point, glm::vec4(1.0f, 0.85f, 0.45f, 0.7f));
            }
            continue;
        }

        const glm::vec3 endPoint = origin + pelletDirection * nearestTargetDistance;
        if (lines) {
            lines->addLine(origin, endPoint, glm::vec4(1.0f, 0.88f, 0.5f, 0.75f));
        }

        if (hitTargetIndex < 0) {
            continue;
        }

        TestTarget& target = m_targets[static_cast<size_t>(hitTargetIndex)];
        const float rawDamage = shot.damage;
        float multiplier = 1.0f;
        if (nearestTargetDistance > shot.falloffStart) {
            const float span = std::max(shot.falloffEnd - shot.falloffStart, 0.001f);
            const float t = std::clamp((nearestTargetDistance - shot.falloffStart) / span, 0.0f, 1.0f);
            multiplier = 1.0f + (shot.falloffMin - 1.0f) * t;
        }
        const float damage = rawDamage * multiplier * (headshot ? shot.headshotMultiplier : 1.0f);

        target.health -= damage;
        target.hitFlash = 0.15f;
        m_totalDamage += damage;
        m_hitMarker = 0.12f;
        m_lastHitHeadshot = headshot;
        outcome.hitTarget = true;
        outcome.headshot = headshot;
        outcome.damage += damage;
        outcome.targetIndex = hitTargetIndex;
        outcome.impactPoint = endPoint;
        ++m_hits;
        if (headshot) ++m_headshots;

        if (target.health <= 0.0f) {
            target.alive = false;
            target.respawnTimer = kRespawnSeconds;
            target.health = 0.0f;
            outcome.killed = true;
            ++m_kills;
            char entry[96];
            std::snprintf(entry, sizeof(entry), "YOU  >  TARGET %d%s", hitTargetIndex + 1,
                          headshot ? "  (HEAD)" : "");
            m_killFeed.push_back(entry);
            if (m_killFeed.size() > 5) m_killFeed.erase(m_killFeed.begin());
            SF_INFO("Target %d eliminated (%s) with %s", hitTargetIndex + 1,
                    headshot ? "headshot" : "body hit", "current weapon");
        }
    }

    return outcome;
}

} // namespace sf
