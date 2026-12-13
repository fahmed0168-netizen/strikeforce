#pragma once

#include <cstdio>
#include <string>

#include <glm/glm.hpp>

#include "Core/Math.h"
#include "Core/Version.h"

namespace sf {

// Milestone 3 combat can be compiled out so a build can ship the earlier
// milestone's behaviour unchanged.
#if defined(SF_ENABLE_COMBAT)
inline constexpr bool kCombatEnabled = (SF_ENABLE_COMBAT != 0);
#else
inline constexpr bool kCombatEnabled = true;
#endif

/// One place for the build's name, so the debug overlay cannot drift behind the
/// release it ships in.
inline constexpr const char* kVersionLabel = SF_VERSION_DISPLAY;

/// The direction the player is looking, from the player's own angles rather than
/// the interpolated camera: a throw and a flash check both need where the eyes
/// actually point this step.
inline glm::vec3 viewForward(float yawDegrees, float pitchDegrees) {
    const float yaw = radiansf(yawDegrees);
    const float pitch = radiansf(pitchDegrees);
    return glm::normalize(glm::vec3(std::cos(yaw) * std::cos(pitch), std::sin(pitch),
                                    std::sin(yaw) * std::cos(pitch)));
}

inline constexpr float kMinSensitivity = 0.05f;
inline constexpr float kMaxSensitivity = 2.0f;
inline constexpr float kMinFieldOfView = 60.0f;
inline constexpr float kMaxFieldOfView = 110.0f;

inline constexpr int kBotCount = 9;
inline constexpr int kLineupCount = 14;
inline constexpr int kPlayerTeam = 0;
inline constexpr int kMaxMatchBots = 9;
/// Handle the shot resolver reports when a bot's bullet reaches the player.
/// Bots report their own index, so the player needs a value none of them use.
inline constexpr int kPlayerHitHandle = -2;
/// Remote players' bodies are addressed in the same hit list as the host and the
/// bots; the base keeps their ids clear of the bot indices.
inline constexpr int kRemoteHitHandleBase = 1000;

inline std::string formatFloat(float value, int decimals = 1) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, static_cast<double>(value));
    return std::string(buffer);
}

} // namespace sf
