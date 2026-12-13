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
constexpr float kArriveDistance = 0.28f;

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
        case BotState::Retreat: return "RETREAT";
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
    m_canSeeTarget = false;
    m_timeSinceSeen = 999.0f;
    m_hasTarget = false;
    m_path.clear();
    m_pathIndex = 0;
    m_hasDestination = false;
    m_hasObjective = false;
    m_repathTimer = 0.0f;
    m_idleTimer = 0.0f;
    m_reactionTimer = 0.0f;
    m_fireCooldown = 0.0f;
    m_magazine = m_weapon.magazine;
    m_reserve = m_weapon.reserve;
    m_reloadTimer = 0.0f;
    m_respawnTimer = 0.0f;
    // One of each per round: a bot that spent its smoke in round one is unarmed
    // for the rest of the match.
    m_smokesLeft = 1;
    m_flashesLeft = 1;
    m_firedTimer = 0.0f;
    m_shotsSeen = m_shotsFired;
    m_repositionTimer = 0.0f;
    m_repositionCooldown = 0.0f;
    m_coverTimer = 0.0f;
    m_coverCooldown = 0.0f;
}

void Bot::setWeapon(const WeaponDefinition& weapon) {
    m_weapon = weapon;
    m_magazine = m_weapon.magazine;
    m_reserve = m_weapon.reserve;
    m_fireCooldown = 0.0f;
    m_reloadTimer = 0.0f;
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
    m_underFireTimer = 2.0f;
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

namespace {
bool lineClear(const CollisionWorld& world, const glm::vec3& from, const glm::vec3& to) {
    const glm::vec3 delta = to - from;
    const float distance = glm::length(delta);
    if (distance < 1e-4f) return true;
    RayHit hit;
    return !world.raycast(from, delta / distance, distance, &hit);
}
} // namespace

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
                           const std::vector<ActorView>& actors, int selfIndex) {
    m_canSeeTarget = false;
    m_distanceToTarget = 0.0f;
    if (m_state == BotState::Dead) return;

    int bestIndex = -1;
    float bestDistance = 0.0f;
    // A flash leaves nothing to see: the sight loop is skipped entirely while
    // the bot is blind, but its ears still work, so it can still be led by a
    // noise it heard before the burst.
    const bool canLook = m_blindTimer <= 0.0f;
    for (size_t i = 0; canLook && i < actors.size(); ++i) {
        if (static_cast<int>(i) == selfIndex) continue;
        const ActorView& actor = actors[i];
        if (!actor.alive) continue;
        // Teammates are never targets, whether or not the bot can see them.
        if (actor.team == m_team) continue;

        const float distance = glm::length(actor.feet - m_feet);
        if (distance > m_config.viewDistance) continue;
        if (!withinFov(actor.eye)) continue;
        const glm::vec3 origin = eyePosition();
        const glm::vec3 toEye = actor.eye - origin;
        const float eyeDistance = glm::length(toEye);
        RayHit hit;
        if (eyeDistance > 1e-4f &&
            world.raycast(origin, toEye / eyeDistance, eyeDistance, &hit)) {
            continue;
        }
        // Smoke between the two is sight lost, not a wall: the bot keeps the
        // last place it saw the target and searches there.
        if (m_smokeField != nullptr && !m_smokeField->empty() &&
            smokeBlocksSight(*m_smokeField, origin, actor.eye)) {
            continue;
        }
        if (bestIndex < 0 || distance < bestDistance) {
            bestIndex = static_cast<int>(i);
            bestDistance = distance;
        }
    }

    if (bestIndex >= 0) {
        m_targetIndex = bestIndex;
        m_targetIsPlayer = actors[static_cast<size_t>(bestIndex)].isPlayer;
        m_canSeeTarget = true;
        m_distanceToTarget = bestDistance;
        m_lastKnownTargetPosition = actors[static_cast<size_t>(bestIndex)].feet;
        m_hasTarget = true;
        m_timeSinceSeen = 0.0f;
        return;
    }

    if (m_targetIndex >= 0) {
        m_distanceToTarget = glm::length(actors[static_cast<size_t>(m_targetIndex)].feet - m_feet);
    }

    // Hearing: a noise from an enemy is a lead, not a sighting.
    for (size_t i = 0; i < actors.size(); ++i) {
        if (static_cast<int>(i) == selfIndex) continue;
        const ActorView& actor = actors[i];
        if (!actor.alive || actor.team == m_team || !actor.madeNoise) continue;
        if (glm::length(actor.noisePosition - m_feet) > m_config.hearingRadius) continue;
        m_lastKnownTargetPosition = actor.noisePosition;
        m_hasTarget = true;
    }
    (void)nav;
}

void Bot::investigate(const glm::vec3& position) {
    if (m_state == BotState::Dead) return;
    m_lastKnownTargetPosition = position;
    m_hasTarget = true;
    if (m_state == BotState::Engage) return;  // deal with the player first
    m_state = BotState::Search;
    m_repathTimer = 0.0f;
}

void Bot::goToObjective(const glm::vec3& position) {
    if (!m_hasObjective || glm::length(position-m_objective) > 0.75f) m_repathTimer = 0.0f;
    m_objective = position;
    m_hasObjective = true;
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
                      const std::vector<ActorView>& actors) {
    m_timeSinceSeen += deltaSeconds;
    if (m_teammateContactTimer > 0.0f) m_teammateContactTimer -= deltaSeconds;
    if (m_retreatCooldown > 0.0f) m_retreatCooldown -= deltaSeconds;
    m_repathTimer -= deltaSeconds;

    if (m_state == BotState::Dead) {
        m_respawnTimer -= deltaSeconds;
        if (m_respawnTimer <= 0.0f) spawn(m_spawnFeet, m_yawDegrees);
        return;
    }

    if (m_magazine <= 0 && m_state != BotState::Reload && m_reserve > 0) {
        m_state = BotState::Reload;
        m_reloadTimer = m_weapon.reloadTime;
    }

    // Repositioning after an engagement: a bot that has just traded shots and lost
    // its target steps a few metres sideways off the line it was seen on, instead
    // of standing in the spot it was shooting from. A hurt bot does not do this,
    // because breaking contact is the more important move and it would be skipped.
    if (m_repositionCooldown > 0.0f) m_repositionCooldown -= deltaSeconds;
    if (m_underFireTimer > 0.0f) m_underFireTimer = std::max(0.0f, m_underFireTimer - deltaSeconds);
    // Gated on knowing something has eyes on it - it was shot at, or a teammate has
    // called an enemy in - rather than on having traded shots at all. A bot that
    // fired once and lost sight has no reason to give up its ground.
    if (m_repositionTimer <= 0.0f && m_repositionCooldown <= 0.0f && !m_canSeeTarget &&
        m_underFireTimer > 0.0f && m_state != BotState::Retreat &&
        m_health > m_config.maxHealth * 0.4f) {
        glm::vec3 side = glm::cross(forward(), glm::vec3(0.0f, 1.0f, 0.0f));
        side.y = 0.0f;
        if (glm::length(side) < 1e-3f) side = glm::vec3(1.0f, 0.0f, 0.0f);
        side = glm::normalize(side);
        // Alternate which way it steps so a side does not all break the same way.
        if ((m_shotsFired % 2) == 0) side = -side;
        m_repositionPoint = nav.nearestWalkable(m_feet + side * m_repositionDistance);
        m_repositionTimer = m_repositionSeconds;
        m_repositionCooldown = 20.0f;
        SF_INFO("BOT_REPOSITION team=%d move=%.1fm", m_team,
                static_cast<double>(glm::length(m_repositionPoint - m_feet)));
        if (m_repathTimer <= 0.0f) setDestination(nav, m_repositionPoint, true);
    }
    if (m_repositionTimer > 0.0f && m_state != BotState::Retreat) {
        m_repositionTimer -= deltaSeconds;
        if (m_repathTimer <= 0.0f) setDestination(nav, m_repositionPoint, false);
        return;
    }
    if (m_repositionTimer > 0.0f) m_repositionTimer = 0.0f;

    // Cover use while fighting. A bot that can see an enemy and is standing in the
    // open is being seen by it, and that is what loses straight trades. It moves to
    // the nearest spot where its head can see the enemy and its body cannot be
    // seen, then fights from there.
    if (m_coverCooldown > 0.0f) m_coverCooldown -= deltaSeconds;
    if (m_coverTimer > 0.0f) {
        m_coverTimer -= deltaSeconds;
        if (m_repathTimer <= 0.0f) setDestination(nav, m_coverPoint, false);
        return;
    }
    // Taking cover is worth doing when something is actually shooting at this bot,
    // or when it is hurt enough that a straight trade is one it loses. Doing it
    // whenever it can see an enemy costs the attack nine points of plant rate: a
    // bot walking to cover is a bot not pushing.
    const bool wantsCover = m_underFireTimer > 0.0f || m_health <= m_config.maxHealth * 0.6f;
    if (m_canSeeTarget && wantsCover && m_state != BotState::Retreat &&
        m_state != BotState::Reload && m_coverCooldown <= 0.0f && m_targetIndex >= 0 &&
        m_targetIndex < static_cast<int>(actors.size()) && m_health > m_config.maxHealth * 0.4f) {
        const glm::vec3 enemyEye = actors[static_cast<size_t>(m_targetIndex)].eye;
        const glm::vec3 chest = m_feet + glm::vec3(0.0f, m_config.eyeHeight * 0.62f, 0.0f);
        if (lineClear(world, chest, enemyEye)) {
            glm::vec3 best(0.0f);
            float bestDistance = 1.0e9f;
            for (int step = 0; step < 16; ++step) {
                const float angle = static_cast<float>(step) * 6.2831853f / 16.0f;
                const glm::vec3 dir(std::cos(angle), 0.0f, std::sin(angle));
                for (float radius : {2.5f, 5.0f}) {
                    const glm::vec3 point = nav.nearestWalkable(m_feet + dir * radius);
                    const float distance = glm::length(point - m_feet);
                    if (distance < 1.0f || distance > 6.0f) continue;
                    const glm::vec3 coverEye = point + glm::vec3(0.0f, m_config.eyeHeight, 0.0f);
                    const glm::vec3 coverChest =
                        point + glm::vec3(0.0f, m_config.eyeHeight * 0.62f, 0.0f);
                    if (!lineClear(world, coverEye, enemyEye)) continue;
                    if (lineClear(world, coverChest, enemyEye)) continue;
                    if (distance < bestDistance) {
                        bestDistance = distance;
                        best = point;
                    }
                }
            }
            if (bestDistance < 1.0e8f) {
                m_coverPoint = best;
                m_coverTimer = 1.6f;
                m_coverCooldown = 6.0f;
                SF_INFO("BOT_COVER team=%d move=%.1fm", m_team, static_cast<double>(bestDistance));
                if (m_repathTimer <= 0.0f) setDestination(nav, m_coverPoint, true);
                return;
            }
        }
        m_coverCooldown = 2.0f;
    }

    if (m_hasObjective && m_state != BotState::Reload && !m_canSeeTarget) {
        m_state = BotState::Search;
        if (m_repathTimer <= 0.0f) setDestination(nav, m_objective, false);
        return;
    }
    // An urgent objective is walked to whether or not someone is shooting at the
    // bot. It still fires, because the weapon logic runs off what it can see.
    if (m_urgentObjective && m_hasObjective && m_state != BotState::Reload &&
        m_repathTimer <= 0.0f) {
        setDestination(nav, m_objective, false);
    }

    // A bot that is losing the trade breaks contact instead of standing in it.
    // Once per cooldown: a wounded bot that has already pulled back fights on
    // rather than running from everything for the rest of the round.
    if (m_state != BotState::Retreat && m_state != BotState::Dead && m_retreatCooldown <= 0.0f &&
        m_health <= m_config.maxHealth * m_config.retreatHealthFraction &&
        (m_canSeeTarget || m_timeSinceSeen < 1.0f)) {
        m_state = BotState::Retreat;
        m_retreatTimer = m_config.retreatSeconds;
        m_retreatCooldown = m_config.retreatCooldownSeconds;
    }

    switch (m_state) {
        case BotState::Retreat: {
            m_retreatTimer -= deltaSeconds;
            const glm::vec3 from =
                m_targetIndex >= 0 && m_targetIndex < static_cast<int>(actors.size())
                    ? actors[static_cast<size_t>(m_targetIndex)].feet
                    : m_lastKnownTargetPosition;
            glm::vec3 away = m_feet - from;
            away.y = 0.0f;
            if (glm::length(away) < 0.5f) away = glm::vec3(1.0f, 0.0f, 0.0f);
            away = glm::normalize(away);
            if (m_repathTimer <= 0.0f) {
                setDestination(nav, nav.nearestWalkable(m_feet + away * 10.0f), false);
            }
            if (m_retreatTimer <= 0.0f) {
                m_state = m_canSeeTarget ? BotState::Engage : BotState::Search;
                m_hasDestination = false;
                m_path.clear();
                m_pathIndex = 0;
            }
            break;
        }
        case BotState::Reload: {
            m_reloadTimer -= deltaSeconds;
            if (m_reloadTimer <= 0.0f) {
                const int needed = m_weapon.magazine - m_magazine;
                const int taken = std::min(needed, m_reserve);
                m_magazine += taken;
                m_reserve -= taken;
                m_state = m_canSeeTarget ? BotState::Engage : BotState::Patrol;
            }
            break;
        }
        case BotState::Engage: {
            if (!m_canSeeTarget && m_timeSinceSeen > m_config.loseSightTime) {
                m_state = m_hasTarget ? BotState::Search : BotState::Patrol;
                m_idleTimer = 0.0f;
                break;
            }
            // Close the distance when far, back off when too close.
            const glm::vec3 targetFeet =
                m_targetIndex >= 0 && m_targetIndex < static_cast<int>(actors.size())
                    ? actors[static_cast<size_t>(m_targetIndex)].feet
                    : m_lastKnownTargetPosition;
            if (m_urgentObjective) {
                // Hold the line it is walking: the site is the objective.
            } else if (m_distanceToTarget > m_config.preferredRange + 6.0f) {
                if (m_repathTimer <= 0.0f) setDestination(nav, targetFeet, false);
            } else if (m_distanceToTarget < m_config.preferredRange - 6.0f) {
                const glm::vec3 away = m_feet - (targetFeet - m_feet);
                if (m_repathTimer <= 0.0f) setDestination(nav, nav.nearestWalkable(away), false);
            } else {
                m_hasDestination = false;
                m_path.clear();
                m_pathIndex = 0;
            }
            break;
        }
        case BotState::Search: {
            if (m_canSeeTarget) {
                m_state = BotState::Engage;
                break;
            }
            if (m_repathTimer <= 0.0f) setDestination(nav, m_lastKnownTargetPosition, false);
            const bool arrived =
                glm::length(m_lastKnownTargetPosition - m_feet) < 2.0f ||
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
            if (m_canSeeTarget) {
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
         m_state == BotState::Retreat ||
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

bool Bot::allyInTheWay(const std::vector<ActorView>& actors) const {
    const glm::vec3 eye = eyePosition();
    glm::vec3 aim = forward();
    if (m_targetIndex >= 0 && m_targetIndex < static_cast<int>(actors.size())) {
        const glm::vec3 toTarget = actors[static_cast<size_t>(m_targetIndex)].eye - eye;
        const float distance = glm::length(toTarget);
        if (distance > 1e-4f) aim = toTarget / distance;
    }
    const float allyClearance = m_config.bodyRadius * 2.0f + 0.35f;
    for (size_t i = 0; i < actors.size(); ++i) {
        const ActorView& actor = actors[i];
        if (!actor.alive || actor.team != m_team) continue;
        if (static_cast<int>(i) == m_targetIndex) continue;
        const glm::vec3 toAlly = actor.eye - eye;
        const float along = glm::dot(toAlly, aim);
        if (along <= 0.0f || along > m_distanceToTarget) continue;
        const glm::vec3 closest = eye + aim * along;
        if (glm::length(actor.eye - closest) <= allyClearance) return true;
    }
    return false;
}

bool Bot::wantsSmoke() const {
    if (m_smokesLeft <= 0 || !m_canSeeTarget) return false;
    if (m_distanceToTarget < 6.0f || m_distanceToTarget > 30.0f) return false;
    // Only to cover a pull-back. Reloading is not a reason: a bot that smokes
    // every reload blinds itself as well as its enemy, the fight it is in lasts
    // longer, and the objective stops getting done.
    if (m_state != BotState::Retreat) return false;
    return m_health <= m_config.maxHealth * 0.6f;
}

void Bot::noteFlashThrown(const glm::vec3& aimPoint) {
    m_flashesLeft = std::max(0, m_flashesLeft - 1);
    m_avertPoint = aimPoint;
    // The fuse, plus a moment for the burst to fade. Long enough that the bot is
    // not looking at its own grenade when it goes off.
    m_avertTimer = 2.1f;
}

bool Bot::wantsFlash(bool allyInBurst) const {
    if (!m_config.grenadeJudgement) return false;
    if (m_flashesLeft <= 0) return false;
    // A visible enemy is a target, not a reason to throw.
    if (m_canSeeTarget) return false;
    // It has to be working from something: its own eyes a moment ago, or a
    // teammate's callout.
    if (!hasTeammateContact() && m_timeSinceSeen > 2.5f) return false;
    // A bot giving ground is not the one pushing, and a hurt bot has no business
    // starting a fight it has to walk into.
    if (m_state == BotState::Retreat) return false;
    if (m_health <= m_config.maxHealth * 0.35f) return false;
    const glm::vec3 toEnemy = m_lastKnownTargetPosition - m_feet;
    const float range = glm::length(toEnemy);
    if (range < 5.0f || range > 18.0f) return false;
    // Blind someone standing in the way of the objective, not someone off to the
    // side of it.
    const glm::vec3 goal = m_hasDestination ? m_destination : m_objective;
    if (m_hasDestination || m_hasObjective) {
        const glm::vec3 toGoal = goal - m_feet;
        if (range > 0.5f && glm::length(toGoal) > 0.5f) {
            const float facing = glm::dot(toEnemy / range, glm::normalize(toGoal));
            if (facing < 0.5f) return false;   // more than 60 degrees off the route
        }
    }
    // Never blind the people you are pushing with.
    if (allyInBurst) return false;
    return true;
}

void Bot::noteTeammateContact(const glm::vec3& position, float age) {
    // Only worth taking when the bot has nothing better: its own eyes beat a
    // teammate's memory, and a stale callout is not a target.
    if (m_canSeeTarget || age > 2.5f) return;
    m_lastKnownTargetPosition = position;
    m_teammateContactTimer = 1.6f;
}

void Bot::updateWeapon(float deltaSeconds, const std::vector<ActorView>& actors,
                       std::vector<BotShot>* shots) {
    if (m_fireCooldown > 0.0f) m_fireCooldown -= deltaSeconds;
    if (m_state == BotState::Dead) return;

    const glm::vec3 eye = eyePosition();
    glm::vec3 aimPoint = m_lastKnownTargetPosition + glm::vec3(0.0f, m_config.eyeHeight, 0.0f);
    if (m_targetIndex >= 0 && m_targetIndex < static_cast<int>(actors.size())) {
        aimPoint = actors[static_cast<size_t>(m_targetIndex)].eye;
    }
    const glm::vec3 toTarget = aimPoint - eye;
    const float distance = glm::length(toTarget);
    if (distance > 1e-4f) {
        const float targetYaw = std::atan2(toTarget.z, toTarget.x) * 180.0f / 3.14159265358979f;
        const float targetPitch =
            std::asin(std::clamp(toTarget.y / distance, -1.0f, 1.0f)) * 180.0f / 3.14159265358979f;
        m_yawDegrees = turnToward(m_yawDegrees, targetYaw, m_config.turnRateDegrees * deltaSeconds);
        m_pitchDegrees = turnToward(m_pitchDegrees, targetPitch,
                                    m_config.turnRateDegrees * deltaSeconds);
    }

    if (m_state != BotState::Engage) {
        m_reactionTimer = m_config.reactionTime;
        m_holdingFireForAlly = false;
        return;
    }
    if (!m_canSeeTarget) return;

    if (m_reactionTimer > 0.0f) {
        m_reactionTimer -= deltaSeconds;
        return;
    }
    // Never shoot through a teammate: the same team check that stops a bot
    // aiming at its own side stops it firing into one.
    m_holdingFireForAlly = allyInTheWay(actors);
    if (m_holdingFireForAlly) return;
    if (m_fireCooldown > 0.0f || m_magazine <= 0) return;
    // Out of range for the weapon it carries: hold fire rather than plink.
    if (m_distanceToTarget > m_weapon.range) return;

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
        shot.damage = m_weapon.damage;
        shot.range = m_weapon.range;
        shot.headshotMultiplier = m_weapon.headshotMultiplier;
        shot.pellets = m_weapon.pellets;
        shot.spreadDegrees = m_weapon.spreadDegrees;
        shot.falloffStart = m_weapon.falloffStart;
        shot.falloffEnd = m_weapon.falloffEnd;
        shot.falloffMin = m_weapon.falloffMin;
        shot.weaponId = m_weapon.id;
        shot.team = m_team;
        shot.shooter = m_shotIndex;
        shots->push_back(shot);
        if (m_state == BotState::Retreat) ++m_retreatShots;
    }
    --m_magazine;
    ++m_shotsFired;
    m_fireCooldown = m_weapon.fireInterval;
}

void Bot::update(float deltaSeconds, const NavMesh& nav, const CollisionWorld& world,
                 const std::vector<ActorView>& actors, int selfIndex,
                 std::vector<BotShot>* shots) {
    // The game's actor list starts with the player, so this bot's own body index
    // is one below its actor index.
    m_shotIndex = selfIndex - 1;
    if (m_blindTimer > 0.0f) m_blindTimer = std::max(0.0f, m_blindTimer - deltaSeconds);
    if (m_shotsFired != m_shotsSeen) {
        m_shotsSeen = m_shotsFired;
        m_firedTimer = 1.5f;
    }
    if (m_firedTimer > 0.0f) m_firedTimer = std::max(0.0f, m_firedTimer - deltaSeconds);
    updatePerception(nav, world, actors, selfIndex);
    updateState(deltaSeconds, nav, world, actors);
    if (m_state == BotState::Dead) {
        updateMovement(deltaSeconds, world);
        return;
    }
    updateWeapon(deltaSeconds, actors, shots);
    updateMovement(deltaSeconds, world);

    // The feet pick a direction; the eyes still cover what the side knows. A
    // callout is worth an angle even while the bot is walking somewhere else.
    if (m_teammateContactTimer > 0.0f && !m_canSeeTarget) {
        const glm::vec3 aimPoint =
            m_lastKnownTargetPosition + glm::vec3(0.0f, m_config.eyeHeight, 0.0f);
        const glm::vec3 toContact = aimPoint - eyePosition();
        const float distance = glm::length(toContact);
        if (distance > 1e-4f) {
            const float targetYaw =
                std::atan2(toContact.z, toContact.x) * 180.0f / 3.14159265358979f;
            const float targetPitch =
                std::asin(std::clamp(toContact.y / distance, -1.0f, 1.0f)) * 180.0f /
                3.14159265358979f;
            m_yawDegrees = turnToward(m_yawDegrees, targetYaw,
                                      m_config.turnRateDegrees * deltaSeconds);
            m_pitchDegrees = turnToward(m_pitchDegrees, targetPitch,
                                        m_config.turnRateDegrees * deltaSeconds);
        }
    }

    // Its own flash is about to pop: look away from it, and keep looking away
    // until the burst has gone, so the bot is not the one it blinds.
    if (m_avertTimer > 0.0f) {
        m_avertTimer = std::max(0.0f, m_avertTimer - deltaSeconds);
        glm::vec3 away = m_feet - m_avertPoint;
        away.y = 0.0f;
        if (glm::length(away) > 1e-3f) {
            away = glm::normalize(away);
            const float awayYaw = std::atan2(away.z, away.x) * 180.0f / 3.14159265358979f;
            m_yawDegrees = turnToward(m_yawDegrees, awayYaw, 900.0f * deltaSeconds);
            m_pitchDegrees = turnToward(m_pitchDegrees, 0.0f, 400.0f * deltaSeconds);
        }
    }
}

} // namespace sf
