#pragma once

#include <cstddef>
#include <vector>

#include <glm/glm.hpp>

#include "Game/SmokeField.h"
#include "Physics/Collision.h"

namespace sf {

enum class GrenadeKind { Smoke, Flash };

const char* grenadeKindName(GrenadeKind kind);

/// Every number the grenades use, in one place so the tests can pin them.
struct GrenadeSpec {
    float throwSpeed = 16.0f;
    float gravity = 20.0f;
    float fuse = 1.9f;
    float radius = 0.09f;
    float bounce = 0.34f;
    float groundFriction = 0.62f;
    float smokeRadius = 4.6f;
    float smokeLife = 16.0f;
    float smokeGrowTime = 1.2f;
    float smokeFadeTime = 2.5f;
    float flashRadius = 16.0f;
    /// Seconds of blindness at the centre of the burst, looking straight at it.
    float flashPeak = 3.4f;
};

struct Grenade {
    GrenadeKind kind = GrenadeKind::Smoke;
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    float fuse = 0.0f;
    int team = 0;
    bool fromPlayer = false;
    bool resting = false;
};

/// One flash that went off. The caller decides who was looking at it.
struct FlashBurst {
    glm::vec3 position{0.0f};
    float radius = 0.0f;
    float peakSeconds = 0.0f;
    int team = 0;
    bool fromPlayer = false;
};

/// Grenades in flight and the smoke they leave behind. Pure logic: it moves the
/// grenades, pops them on the fuse, and answers how much smoke sits between two
/// points. No rendering and no OpenGL, so the whole thing runs in the tests.
class GrenadeSystem {
public:
    void configure(const GrenadeSpec& spec) { m_spec = spec; }
    const GrenadeSpec& spec() const { return m_spec; }

    /// Throws a grenade from origin along direction. Returns false when the
    /// throw is refused.
    bool throwGrenade(GrenadeKind kind, const glm::vec3& origin, const glm::vec3& direction,
                      int team, bool fromPlayer);

    void update(float deltaSeconds, const CollisionWorld& world);
    void clear();

    const std::vector<Grenade>& grenades() const { return m_grenades; }
    const std::vector<SmokeCloud>& clouds() const { return m_clouds; }
    const std::vector<FlashBurst>& bursts() const { return m_bursts; }
    void clearBursts() { m_bursts.clear(); }

    std::size_t smokeCount() const;
    std::size_t flashCount() const;

    /// How long a flash blinds an eye at eye looking along forward. Zero when the
    /// eye is out of range or the burst is behind a wall.
    static float flashSeconds(const FlashBurst& burst, const glm::vec3& eye,
                              const glm::vec3& forward, const CollisionWorld& world);

private:
    void detonate(std::size_t index);

    GrenadeSpec m_spec;
    std::vector<Grenade> m_grenades;
    std::vector<SmokeCloud> m_clouds;
    std::vector<FlashBurst> m_bursts;
};

} // namespace sf
