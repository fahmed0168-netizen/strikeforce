#pragma once

#include <glm/glm.hpp>

#include "Graphics/Frustum.h"

namespace sf {

/// First-person camera. Position and angles are plain state so the game loop
/// can interpolate them between fixed simulation steps.
class Camera {
public:
    void setPerspective(float verticalFovDegrees, float aspect, float nearPlane, float farPlane);
    void setAspect(float aspect);
    void setFieldOfView(float verticalFovDegrees);
    float fieldOfView() const { return m_fovDegrees; }
    float nearPlane() const { return m_nearPlane; }
    float farPlane() const { return m_farPlane; }

    void setPosition(const glm::vec3& position) { m_position = position; }
    const glm::vec3& position() const { return m_position; }

    void setAngles(float yawDegrees, float pitchDegrees);
    float yaw() const { return m_yawDegrees; }
    float pitch() const { return m_pitchDegrees; }

    /// Applies a mouse delta in pixels. Sensitivity is in degrees per pixel.
    void addLook(float deltaXPixels, float deltaYPixels, float sensitivity);

    glm::vec3 forward() const;
    glm::vec3 right() const;
    glm::vec3 up() const;

    glm::mat4 viewMatrix() const;
    glm::mat4 projectionMatrix() const;
    Frustum frustum() const;

private:
    glm::vec3 m_position{0.0f, 1.7f, 0.0f};
    float m_yawDegrees = -90.0f;
    float m_pitchDegrees = 0.0f;
    float m_fovDegrees = 75.0f;
    float m_aspect = 16.0f / 9.0f;
    float m_nearPlane = 0.05f;
    float m_farPlane = 400.0f;
};

} // namespace sf
