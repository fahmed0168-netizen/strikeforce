#include "Game/Grenades.h"

#include <algorithm>
#include <cmath>

namespace sf {

const char* grenadeKindName(GrenadeKind kind) {
    switch (kind) {
        case GrenadeKind::Smoke: return "SMOKE";
        case GrenadeKind::Flash: return "FLASH";
    }
    return "SMOKE";
}

bool GrenadeSystem::throwGrenade(GrenadeKind kind, const glm::vec3& origin,
                                 const glm::vec3& direction, int team, bool fromPlayer) {
    const float length = glm::length(direction);
    if (length < 1e-4f) return false;
    Grenade grenade;
    grenade.kind = kind;
    grenade.position = origin;
    grenade.velocity = direction / length * m_spec.throwSpeed;
    grenade.fuse = m_spec.fuse;
    grenade.team = team;
    grenade.fromPlayer = fromPlayer;
    m_grenades.push_back(grenade);
    return true;
}

void GrenadeSystem::update(float deltaSeconds, const CollisionWorld& world) {
    if (deltaSeconds <= 0.0f) return;
    // Short substeps: a grenade at 16 m/s would tunnel through a wall inside one
    // 16 ms frame otherwise.
    const int steps = std::max(1, static_cast<int>(std::ceil(deltaSeconds / 0.008f)));
    const float step = deltaSeconds / static_cast<float>(steps);

    for (std::size_t index = 0; index < m_grenades.size(); ++index) {
        Grenade& grenade = m_grenades[index];
        grenade.fuse -= deltaSeconds;
        for (int sub = 0; sub < steps && !grenade.resting; ++sub) {
            grenade.velocity.y -= m_spec.gravity * step;
            const glm::vec3 move = grenade.velocity * step;
            const float distance = glm::length(move);
            if (distance < 1e-5f) continue;
            const glm::vec3 direction = move / distance;
            RayHit hit;
            if (world.raycast(grenade.position, direction, distance + m_spec.radius, &hit) &&
                hit.hit) {
                const glm::vec3 normal = glm::length(hit.normal) > 1e-4f
                                             ? glm::normalize(hit.normal)
                                             : glm::vec3(0.0f, 1.0f, 0.0f);
                grenade.position = hit.point + normal * m_spec.radius;
                const float into = glm::dot(grenade.velocity, normal);
                grenade.velocity -= normal * (into * (1.0f + m_spec.bounce));
                // Tangential speed bleeds off on a bounce, which is what stops a
                // grenade sliding for ever along a wall.
                const glm::vec3 normalPart = normal * glm::dot(grenade.velocity, normal);
                grenade.velocity = normalPart + (grenade.velocity - normalPart) * m_spec.groundFriction;
                if (glm::length(grenade.velocity) < 0.8f) {
                    grenade.velocity = glm::vec3(0.0f);
                    grenade.resting = true;
                }
            } else {
                grenade.position += move;
            }
        }
    }

    for (std::size_t index = m_grenades.size(); index-- > 0;) {
        if (m_grenades[index].fuse > 0.0f) continue;
        detonate(index);
        m_grenades.erase(m_grenades.begin() + static_cast<std::ptrdiff_t>(index));
    }

    for (SmokeCloud& cloud : m_clouds) cloud.age += deltaSeconds;
    m_clouds.erase(std::remove_if(m_clouds.begin(), m_clouds.end(),
                                  [](const SmokeCloud& cloud) { return !cloud.alive(); }),
                   m_clouds.end());
}

void GrenadeSystem::detonate(std::size_t index) {
    const Grenade& grenade = m_grenades[index];
    if (grenade.kind == GrenadeKind::Smoke) {
        SmokeCloud cloud;
        cloud.center = grenade.position;
        cloud.radius = m_spec.smokeRadius;
        cloud.lifetime = m_spec.smokeLife;
        cloud.growTime = m_spec.smokeGrowTime;
        cloud.fadeTime = m_spec.smokeFadeTime;
        // Start just off zero so the cloud has some size on the frame it pops.
        cloud.age = 0.02f;
        m_clouds.push_back(cloud);
        return;
    }
    FlashBurst burst;
    burst.position = grenade.position;
    burst.radius = m_spec.flashRadius;
    burst.peakSeconds = m_spec.flashPeak;
    burst.team = grenade.team;
    burst.fromPlayer = grenade.fromPlayer;
    m_bursts.push_back(burst);
}

void GrenadeSystem::clear() {
    m_grenades.clear();
    m_clouds.clear();
    m_bursts.clear();
}

std::size_t GrenadeSystem::smokeCount() const {
    std::size_t count = 0;
    for (const Grenade& grenade : m_grenades) {
        if (grenade.kind == GrenadeKind::Smoke) ++count;
    }
    return count + m_clouds.size();
}

std::size_t GrenadeSystem::flashCount() const {
    std::size_t count = 0;
    for (const Grenade& grenade : m_grenades) {
        if (grenade.kind == GrenadeKind::Flash) ++count;
    }
    return count;
}

float GrenadeSystem::flashSeconds(const FlashBurst& burst, const glm::vec3& eye,
                                  const glm::vec3& forward, const CollisionWorld& world) {
    const glm::vec3 toBurst = burst.position - eye;
    const float distance = glm::length(toBurst);
    if (distance > burst.radius) return 0.0f;
    const glm::vec3 direction = distance > 1e-4f ? toBurst / distance : glm::vec3(0.0f, 0.0f, 1.0f);
    RayHit hit;
    if (world.raycast(eye, direction, distance, &hit) && hit.hit) return 0.0f;
    // A flash is a lamp: it is brightest up close but still strong across a
    // room, so the falloff is shallow and then flattens out near the burst.
    const float falloff = std::clamp(1.6f - distance / burst.radius, 0.0f, 1.0f);
    const glm::vec3 facing = glm::length(forward) > 1e-4f ? glm::normalize(forward)
                                                          : glm::vec3(0.0f, 0.0f, 1.0f);
    const float look = std::clamp(glm::dot(direction, facing), 0.0f, 1.0f);
    // Looking at it blinds hardest, but a burst beside you still takes your
    // sight for a moment, which is how a flash reads in a real round.
    const float strength = falloff * (0.35f + 0.65f * look);
    return burst.peakSeconds * strength;
}

} // namespace sf
