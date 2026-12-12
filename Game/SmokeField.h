#pragma once

#include <vector>

#include <glm/glm.hpp>

namespace sf {

/// A live smoke volume. Pure data with no rendering and no game state, so the
/// bots, the tests and the renderer all reason about the same shape.
struct SmokeCloud {
    glm::vec3 center{0.0f};
    float radius = 4.5f;
    float age = 0.0f;
    float lifetime = 16.0f;
    /// Seconds the cloud takes to reach full size.
    float growTime = 1.2f;
    /// Seconds the cloud takes to thin out at the end of its life.
    float fadeTime = 2.5f;

    bool alive() const { return age < lifetime; }
    /// 0 while it is popping, 1 once it has filled out, then back down as it
    /// thins away.
    float fullness() const;
    float currentRadius() const { return radius * fullness(); }
};

/// How much of the segment from a to b runs inside smoke, 0..1. This is the
/// number the bots and the flash check share, so what a bot cannot see through
/// is exactly what the player cannot see through.
float smokeCoverage(const std::vector<SmokeCloud>& clouds, const glm::vec3& a, const glm::vec3& b);

/// True when enough of the segment is smoked off that sight through it is lost.
bool smokeBlocksSight(const std::vector<SmokeCloud>& clouds, const glm::vec3& a, const glm::vec3& b,
                      float threshold = 0.25f);

} // namespace sf
