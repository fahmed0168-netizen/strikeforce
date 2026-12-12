#include "PlayerController.h"

#include <algorithm>
#include <cmath>

#include "Core/Math.h"

namespace sf {

const char* playerStateName(PlayerState state) {
    switch (state) {
    case PlayerState::Standing: return "STANDING";
    case PlayerState::Walking: return "WALKING";
    case PlayerState::Running: return "RUNNING";
    case PlayerState::Crouching: return "CROUCHING";
    case PlayerState::Jumping: return "JUMPING";
    case PlayerState::Falling: return "FALLING";
    case PlayerState::Spectating: return "SPECTATING";
    case PlayerState::Dead: return "DEAD";
    }
    return "UNKNOWN";
}

CapsuleShape PlayerController::capsule() const {
    CapsuleShape shape;
    shape.radius = m_config.radius;
    shape.height = m_crouched ? m_config.crouchHeight : m_config.standHeight;
    return shape;
}

float PlayerController::eyeHeight() const {
    return m_crouched ? m_config.eyeHeightCrouching : m_config.eyeHeightStanding;
}

glm::vec3 PlayerController::eyePosition() const {
    return m_position + glm::vec3(0.0f, eyeHeight(), 0.0f);
}

void PlayerController::spawn(const glm::vec3& feetPosition, float yawDegrees,
                             float pitchDegrees) {
    m_position = feetPosition;
    m_velocity = glm::vec3(0.0f);
    m_yawDegrees = yawDegrees;
    m_pitchDegrees = clampf(pitchDegrees, -89.0f, 89.0f);
    m_crouched = false;
    m_wantsCrouch = false;
    m_grounded = false;
    m_state = PlayerState::Falling;
}

void PlayerController::teleport(const glm::vec3& feetPosition, float yawDegrees,
                                float pitchDegrees) {
    m_position = feetPosition;
    m_velocity = glm::vec3(0.0f);
    m_yawDegrees = yawDegrees;
    m_pitchDegrees = clampf(pitchDegrees, -89.0f, 89.0f);
}

void PlayerController::setCrouched(bool crouched) {
    m_crouched = crouched;
    m_wantsCrouch = crouched;
}

void PlayerController::setViewAngles(float yawDegrees, float pitchDegrees) {
    m_yawDegrees = yawDegrees;
    m_pitchDegrees = clampf(pitchDegrees, -89.0f, 89.0f);
}

void PlayerController::applySmoothedLook(float yawDegrees, float pitchDegrees) {
    m_yawDegrees = std::fmod(yawDegrees, 360.0f);
    if (m_yawDegrees > 180.0f) m_yawDegrees -= 360.0f;
    if (m_yawDegrees < -180.0f) m_yawDegrees += 360.0f;
    m_pitchDegrees = clampf(pitchDegrees, -89.0f, 89.0f);
}

void PlayerController::addLook(float deltaXPixels, float deltaYPixels, float sensitivity) {
    m_yawDegrees = std::fmod(m_yawDegrees + deltaXPixels * sensitivity, 360.0f);
    m_pitchDegrees = clampf(m_pitchDegrees - deltaYPixels * sensitivity, -89.0f, 89.0f);
    if (m_yawDegrees > 180.0f) m_yawDegrees -= 360.0f;
    if (m_yawDegrees < -180.0f) m_yawDegrees += 360.0f;
}

void PlayerController::update(const PlayerInputState& input, float deltaSeconds) {
    if (deltaSeconds <= 0.0f) return;
    const float dt = std::min(deltaSeconds, 0.1f);

    // --- Crouch: only stand up when there is head room. ---
    m_wantsCrouch = input.crouch;
    if (m_wantsCrouch && !m_crouched) {
        m_crouched = true;
    } else if (!m_wantsCrouch && m_crouched) {
        CapsuleShape standing;
        standing.radius = m_config.radius;
        standing.height = m_config.standHeight;
        if (!m_world || !m_world->overlaps(m_position, standing)) {
            m_crouched = false;
        }
    }

    // --- Horizontal acceleration. ---
    glm::vec3 wish = input.wishDirection;
    wish.y = 0.0f;
    const float wishLength = glm::length(wish);
    if (wishLength > 1e-4f) wish /= wishLength;

    const float targetSpeed = m_crouched ? m_config.crouchSpeed
                                         : (input.sprint ? m_config.runSpeed : m_config.walkSpeed);
    const glm::vec3 targetVelocity = wish * targetSpeed;

    glm::vec3 horizontal(m_velocity.x, 0.0f, m_velocity.z);
    if (m_grounded) {
        const float rate = wishLength > 1e-4f ? m_config.groundAcceleration
                                              : m_config.groundDeceleration;
        const glm::vec3 difference = targetVelocity - horizontal;
        const float maxChange = rate * dt;
        const float differenceLength = glm::length(difference);
        horizontal += differenceLength > maxChange
                          ? difference / differenceLength * maxChange
                          : difference;
    } else if (wishLength > 1e-4f) {
        // Air control: steer toward the wish direction without adding speed
        // beyond the current horizontal speed.
        const glm::vec3 difference = targetVelocity - horizontal;
        const float maxChange = m_config.airAcceleration * dt * m_config.airControl;
        const float differenceLength = glm::length(difference);
        horizontal += differenceLength > maxChange
                          ? difference / differenceLength * maxChange
                          : difference;
    }

    // --- Jump and gravity. ---
    float vertical = m_velocity.y;
    if (m_grounded && input.jump && !m_crouched) {
        vertical = m_config.jumpSpeed;
        m_grounded = false;
    }
    if (!m_grounded) {
        vertical -= m_config.gravity * dt;
        vertical = std::max(vertical, -m_config.terminalVelocity);
    } else if (vertical < 0.0f) {
        vertical = 0.0f;
    }

    m_velocity = glm::vec3(horizontal.x, vertical, horizontal.z);

    // --- Move and collide. ---
    const CapsuleShape shape = capsule();
    const glm::vec3 delta = m_velocity * dt;
    if (m_world) {
        const MoveResult result =
            m_world->move(m_position, shape, delta, m_config.stepHeight, m_config.walkableNormalY);
        const glm::vec3 actualDelta = result.position - m_position;
        m_position = result.position;

        const bool wasGrounded = m_grounded;
        m_grounded = result.grounded;
        if (m_grounded && m_velocity.y < 0.0f) m_velocity.y = 0.0f;
        if (result.hitCeiling && m_velocity.y > 0.0f) m_velocity.y = 0.0f;

        // A blocked horizontal move must not keep reporting speed we never got.
        if (result.hitWall) {
            if (std::fabs(actualDelta.x) < std::fabs(delta.x) * 0.5f) m_velocity.x *= 0.2f;
            if (std::fabs(actualDelta.z) < std::fabs(delta.z) * 0.5f) m_velocity.z *= 0.2f;
        }
        if (!wasGrounded && m_grounded && m_velocity.y <= 0.0f) {
            m_velocity.y = 0.0f;
        }
    } else {
        m_position += delta;
    }

    // --- State for the HUD and for animation later. ---
    const float horizontalSpeed = glm::length(glm::vec2(m_velocity.x, m_velocity.z));
    if (!m_grounded) {
        m_state = m_velocity.y > 0.2f ? PlayerState::Jumping : PlayerState::Falling;
    } else if (m_crouched) {
        m_state = PlayerState::Crouching;
    } else if (horizontalSpeed > m_config.walkSpeed + 0.4f) {
        m_state = PlayerState::Running;
    } else if (horizontalSpeed > 0.25f) {
        m_state = PlayerState::Walking;
    } else {
        m_state = PlayerState::Standing;
    }
}

} // namespace sf
