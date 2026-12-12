#include "Graphics/Camera.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include "Core/Math.h"

namespace sf {

void Camera::setPerspective(float verticalFovDegrees, float aspect, float nearPlane, float farPlane) {
    m_fovDegrees = clampf(verticalFovDegrees, 40.0f, 120.0f);
    m_aspect = aspect > 0.0f ? aspect : 16.0f / 9.0f;
    m_nearPlane = nearPlane > 0.0f ? nearPlane : 0.05f;
    m_farPlane = farPlane > m_nearPlane ? farPlane : m_nearPlane + 100.0f;
}

void Camera::setAspect(float aspect) {
    if (aspect > 0.0f) m_aspect = aspect;
}

void Camera::setFieldOfView(float verticalFovDegrees) {
    m_fovDegrees = clampf(verticalFovDegrees, 40.0f, 120.0f);
}

void Camera::setAngles(float yawDegrees, float pitchDegrees) {
    m_yawDegrees = yawDegrees;
    m_pitchDegrees = clampf(pitchDegrees, -89.0f, 89.0f);
}

void Camera::addLook(float deltaXPixels, float deltaYPixels, float sensitivity) {
    m_yawDegrees = std::fmod(m_yawDegrees + deltaXPixels * sensitivity, 360.0f);
    m_pitchDegrees = clampf(m_pitchDegrees - deltaYPixels * sensitivity, -89.0f, 89.0f);
    if (m_yawDegrees > 180.0f) m_yawDegrees -= 360.0f;
    if (m_yawDegrees < -180.0f) m_yawDegrees += 360.0f;
}

glm::vec3 Camera::forward() const {
    const float yaw = radiansf(m_yawDegrees);
    const float pitch = radiansf(m_pitchDegrees);
    return glm::normalize(glm::vec3(std::cos(yaw) * std::cos(pitch), std::sin(pitch),
                                    std::sin(yaw) * std::cos(pitch)));
}

glm::vec3 Camera::right() const {
    return glm::normalize(glm::cross(forward(), glm::vec3(0.0f, 1.0f, 0.0f)));
}

glm::vec3 Camera::up() const { return glm::normalize(glm::cross(right(), forward())); }

glm::mat4 Camera::viewMatrix() const {
    return glm::lookAt(m_position, m_position + forward(), glm::vec3(0.0f, 1.0f, 0.0f));
}

glm::mat4 Camera::projectionMatrix() const {
    return glm::perspective(radiansf(m_fovDegrees), m_aspect, m_nearPlane, m_farPlane);
}

Frustum Camera::frustum() const {
    Frustum result;
    result.fromViewProjection(projectionMatrix() * viewMatrix());
    return result;
}

} // namespace sf
