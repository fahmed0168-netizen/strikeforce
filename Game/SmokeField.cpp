#include "Game/SmokeField.h"

#include <algorithm>
#include <cmath>

namespace sf {

float SmokeCloud::fullness() const {
    if (age <= 0.0f) return 0.0f;
    const float grow = growTime > 0.0f ? std::min(1.0f, age / growTime) : 1.0f;
    // A cloud swells fast and then sits at full size; the last seconds thin it
    // out so a cloud never vanishes in one frame.
    const float grown = grow * grow * (3.0f - 2.0f * grow);
    const float remaining = lifetime - age;
    const float fade = fadeTime > 0.0f ? std::clamp(remaining / fadeTime, 0.0f, 1.0f) : 1.0f;
    return grown * fade;
}

float smokeCoverage(const std::vector<SmokeCloud>& clouds, const glm::vec3& a, const glm::vec3& b) {
    const glm::vec3 delta = b - a;
    const float length = glm::length(delta);
    if (length < 1e-5f) return 0.0f;
    const glm::vec3 direction = delta / length;

    float covered = 0.0f;
    for (const SmokeCloud& cloud : clouds) {
        if (!cloud.alive()) continue;
        const float radius = cloud.currentRadius();
        if (radius <= 0.05f) continue;
        const glm::vec3 toCenter = cloud.center - a;
        float along = glm::dot(toCenter, direction);
        along = std::clamp(along, 0.0f, length);
        const glm::vec3 closest = a + direction * along;
        const float distance = glm::length(closest - cloud.center);
        if (distance >= radius) continue;
        // Chord of the sphere along the segment, through the closest point.
        const float halfChord = std::sqrt(std::max(0.0f, radius * radius - distance * distance));
        const float start = std::max(0.0f, along - halfChord);
        const float end = std::min(length, along + halfChord);
        if (end <= start) continue;
        // Each cloud counts by how opaque it is right now, so a cloud that is
        // still popping covers less.
        covered += (end - start) / length * cloud.fullness();
    }
    return std::clamp(covered, 0.0f, 1.0f);
}

bool smokeBlocksSight(const std::vector<SmokeCloud>& clouds, const glm::vec3& a, const glm::vec3& b,
                      float threshold) {
    return smokeCoverage(clouds, a, b) >= threshold;
}

} // namespace sf
