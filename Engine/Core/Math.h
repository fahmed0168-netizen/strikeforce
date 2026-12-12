#pragma once

#include <algorithm>
#include <cmath>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace sf {

constexpr float kPi = 3.14159265358979323846f;

inline float clampf(float value, float low, float high) { return std::clamp(value, low, high); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float radiansf(float degrees) { return degrees * (kPi / 180.0f); }
inline float degreesf(float radians) { return radians * (180.0f / kPi); }

/// Frame-rate independent exponential smoothing toward a target value.
inline float smoothTowards(float current, float target, float rate, float deltaSeconds) {
    const float t = 1.0f - std::exp(-rate * deltaSeconds);
    return current + (target - current) * t;
}

inline glm::vec3 smoothTowards(const glm::vec3& current, const glm::vec3& target, float rate,
                              float deltaSeconds) {
    const float t = 1.0f - std::exp(-rate * deltaSeconds);
    return current + (target - current) * t;
}

inline glm::mat4 composeTransform(const glm::vec3& position, const glm::vec3& eulerDegrees,
                                 const glm::vec3& scale) {
    glm::mat4 model(1.0f);
    model = glm::translate(model, position);
    model = glm::rotate(model, radiansf(eulerDegrees.y), glm::vec3(0.0f, 1.0f, 0.0f));
    model = glm::rotate(model, radiansf(eulerDegrees.x), glm::vec3(1.0f, 0.0f, 0.0f));
    model = glm::rotate(model, radiansf(eulerDegrees.z), glm::vec3(0.0f, 0.0f, 1.0f));
    model = glm::scale(model, scale);
    return model;
}

} // namespace sf
