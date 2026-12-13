#include "Game/GameApp.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <limits>
#include <thread>

#include <glad/gl.h>
#include <glm/gtc/matrix_transform.hpp>

#include "Core/FileSystem.h"
#include "Core/Version.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "Game/GameConstants.h"
#include "Game/MapBuilder.h"
#include "Game/ImportedWeapon.h"
#include "Game/BotLoadout.h"
#include "Game/BombPlan.h"
#include "Graphics/Texture.h"

namespace sf {

// Reading and writing strikeforce.cfg: the graphics controls, the settings file
// itself, and the values the menus and the renderer share.

bool GameApp::readGraphicsSettings(int* msaa, std::string* preset) const {
    std::string text;
    if (!fsutil::readTextFile(m_settingsPath, text)) return false;
    bool sawMsaa = false;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        const std::string line =
            text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? text.size() : end + 1;
        const std::size_t space = line.find(' ');
        if (space == std::string::npos) continue;
        const std::string key = line.substr(0, space);
        const std::string value = line.substr(space + 1);
        if (key == "msaa") {
            *msaa = std::clamp(std::atoi(value.c_str()), 0, 4);
            sawMsaa = true;
        } else if (key == "preset") {
            if (qualityPresetByName(value)) *preset = value;
        }
    }
    // A file written before 2.4.0 has no msaa line and carries whatever the old
    // build's own default was, which was HIGH. That was never a choice anybody made
    // on a GT 210, so it is migrated once rather than honoured forever.
    if (!sawMsaa && *preset == "HIGH") {
        SF_INFO("Settings file predates the graphics defaults and carried HIGH; using LOW once");
        *preset = "LOW";
    }
    return true;
}

void GameApp::loadSettings() {
    std::string text;
    if (!fsutil::readTextFile(m_settingsPath, text)) {
        SF_INFO("No settings file yet; using defaults (sensitivity %.3f deg/px)", m_sensitivity);
        return;
    }
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? text.size() : end + 1;
        const std::size_t space = line.find(' ');
        if (space == std::string::npos) continue;
        const std::string key = line.substr(0, space);
        const std::string value = line.substr(space + 1);
        if (key == "sensitivity") {
            m_sensitivity = clampf(static_cast<float>(std::atof(value.c_str())), kMinSensitivity,
                                   kMaxSensitivity);
        } else if (key == "volume") {
            m_volume = clampf(static_cast<float>(std::atof(value.c_str())), 0.0f, 1.0f);
            m_audio.setMasterVolume(m_volume);
        } else if (key == "fov") {
            m_fieldOfView = clampf(static_cast<float>(std::atof(value.c_str())), kMinFieldOfView,
                                   kMaxFieldOfView);
        } else if (key == "mode") {
            GameMode mode = GameMode::Defusal;
            if (gameModeFromName(value, &mode)) m_mode = mode;
        } else if (key == "map") {
            if (mapIndexOf(value) >= 0) m_mapId = value;
        } else if (key == "matchminutes") {
            m_matchMinutes = std::clamp(std::atoi(value.c_str()), 5, 15);
        } else if (key == "difficulty") {
            m_difficulty = difficultyFromKey(value);
        } else if (key == "debug") {
            m_showDebugOverlay = value == "on" || value == "1" || value == "true";
        } else if (key == "preset") {
            if (const QualityPreset* preset = qualityPresetByName(value)) adoptPreset(*preset);
        } else if (key == "shadows") {
            m_graphics.shadows = value == "on" || value == "1" || value == "true";
        } else if (key == "shadowmap") {
            m_graphics.shadowMapSize = std::clamp(std::atoi(value.c_str()), 256, 2048);
        } else if (key == "lights") {
            m_graphics.pointLights = std::clamp(std::atoi(value.c_str()), 0, 8);
        } else if (key == "fog") {
            m_graphics.fog = value == "on" || value == "1" || value == "true";
        } else if (key == "aniso") {
            m_graphics.anisotropy = value == "on" || value == "1" || value == "true";
        } else if (key == "particles") {
            m_graphics.particleQuality = std::clamp(std::atoi(value.c_str()), 0, 2);
        } else if (key == "effects") {
            m_graphics.effectsQuality = std::clamp(std::atoi(value.c_str()), 0, 2);
        } else if (key == "renderscale") {
            m_graphics.renderScale =
                clampf(static_cast<float>(std::atof(value.c_str())), 0.5f, 1.0f);
        } else if (key == "distance") {
            m_graphics.renderDistance =
                clampf(static_cast<float>(std::atof(value.c_str())), 150.0f, 800.0f);
        }
    }
    applyGraphicsControls();
    SF_INFO("Loaded settings from %s", m_settingsPath.c_str());
}

void GameApp::saveSettings() const {
    if (m_settingsPath.empty()) return;
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer),
                  "sensitivity %.3f\nfov %.0f\nvolume %.2f\npreset %s\nmsaa %d\ndebug %s\n"
                  "difficulty %s\nshadows %s\nshadowmap %d\nlights %d\nfog %s\naniso %s\n"
                  "distance %.0f\nrenderscale %.2f\nparticles %d\neffects %d\n"
                  "mode %s\nmatchminutes %d\nmap %s\n",
                  m_sensitivity, m_fieldOfView, m_volume, m_presetName.c_str(), m_options.msaa,
                  m_showDebugOverlay ? "on" : "off", difficultyKey(m_difficulty),
                  m_graphics.shadows ? "on" : "off", m_graphics.shadowMapSize,
                  m_graphics.pointLights, m_graphics.fog ? "on" : "off",
                  m_graphics.anisotropy ? "on" : "off", m_graphics.renderDistance,
                  m_graphics.renderScale, m_graphics.particleQuality,
                  m_graphics.effectsQuality,
                  m_mode == GameMode::Deathmatch ? "deathmatch" : "defusal", m_matchMinutes,
                  m_mapId.c_str());
    if (!fsutil::writeTextFile(m_settingsPath, buffer)) {
        SF_WARN("Could not write the settings file %s", m_settingsPath.c_str());
    }
}


} // namespace sf
