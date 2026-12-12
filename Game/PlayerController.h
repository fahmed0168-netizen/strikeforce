#pragma once

#include <string>

#include <glm/glm.hpp>

#include "Physics/Collision.h"

namespace sf {

/// The gameplay states the player controller can be in (spec section 4).
enum class PlayerState {
    Standing,
    Walking,
    Running,
    Crouching,
    Jumping,
    Falling,
    Spectating,
    Dead,
};

const char* playerStateName(PlayerState state);

/// One fixed-step worth of player intent. The camera turns are applied by the
/// caller; this structure only carries what changes movement.
struct PlayerInputState {
    glm::vec3 wishDirection{0.0f}; // world space, horizontal, length 0 or 1
    bool jump = false;
    bool crouch = false;
    bool sprint = false;
};

/// Tunable movement values, all in metres and seconds.
struct PlayerConfig {
    float walkSpeed = 4.6f;
    float runSpeed = 7.6f;
    float crouchSpeed = 2.3f;
    float groundAcceleration = 55.0f;
    float groundDeceleration = 42.0f;
    float airAcceleration = 12.0f;
    float airControl = 0.35f;
    float gravity = 18.0f;
    float jumpSpeed = 5.6f;
    float terminalVelocity = 40.0f;
    float standHeight = 1.80f;
    float crouchHeight = 1.20f;
    float radius = 0.35f;
    float stepHeight = 0.42f;
    float eyeHeightStanding = 1.62f;
    float eyeHeightCrouching = 1.02f;
    float walkableNormalY = 0.7f;
};

/// First-person movement: acceleration, friction, gravity, jumping, crouching,
/// step-up and collision against the static collision world.
class PlayerController {
public:
    void configure(const PlayerConfig& config) { m_config = config; }
    const PlayerConfig& config() const { return m_config; }

    void setWorld(const CollisionWorld* world) { m_world = world; }
    void spawn(const glm::vec3& feetPosition, float yawDegrees, float pitchDegrees);

    /// Advances one fixed simulation step.
    void update(const PlayerInputState& input, float deltaSeconds);

    void addLook(float deltaXPixels, float deltaYPixels, float sensitivity);

    const glm::vec3& feetPosition() const { return m_position; }
    glm::vec3 eyePosition() const;
    glm::vec3 velocity() const { return m_velocity; }
    float yaw() const { return m_yawDegrees; }
    float pitch() const { return m_pitchDegrees; }
    bool grounded() const { return m_grounded; }
    bool crouched() const { return m_crouched; }
    PlayerState state() const { return m_state; }
    float eyeHeight() const;

    /// Teleport for capture runs and debug commands. The caller is responsible
    /// for choosing a position that is not inside geometry.
    void teleport(const glm::vec3& feetPosition, float yawDegrees, float pitchDegrees);
    void setCrouched(bool crouched);
    /// Changes the view angles without touching movement state (used by the
    /// screenshot tour and by debug commands).
    void setViewAngles(float yawDegrees, float pitchDegrees);
    /// Same, but wraps yaw and is safe to call every frame while the player is
    /// moving: looking must never reset movement state.
    void applySmoothedLook(float yawDegrees, float pitchDegrees);

    CapsuleShape capsule() const;

private:
    PlayerConfig m_config;
    const CollisionWorld* m_world = nullptr;

    glm::vec3 m_position{0.0f};
    glm::vec3 m_velocity{0.0f};
    float m_yawDegrees = -90.0f;
    float m_pitchDegrees = 0.0f;
    bool m_grounded = false;
    bool m_crouched = false;
    bool m_wantsCrouch = false;
    PlayerState m_state = PlayerState::Falling;
};

} // namespace sf
