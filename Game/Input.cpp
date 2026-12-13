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

// Turning keys and the mouse into what the game does: the menu, the buy menu and
// the console, the player's movement and weapon handling, and the scripted walk
// the verification pass follows.

void GameApp::processInput(double frameDelta) {
    Input& input = m_window.input();

    if (input.keyPressed(Key::Escape)) {
        if (m_console.isOpen()) {
            m_console.close();
        } else if (m_screen == Screen::Playing) {
            setScreen(Screen::Paused);
        } else if (m_screen == Screen::Paused) {
            setScreen(Screen::Playing);
        } else if (m_screen == Screen::Settings || m_screen == Screen::Controls) {
            setScreen(m_screenBeforeSettings);
        }
    }

    if (menuIsOpen()) {
        updateMenuInput();
        return;
    }

    if (input.keyPressed(Key::Grave)) {
        m_console.toggle();
        if (m_console.isOpen() && m_cursorCaptured) {
            m_window.setCursorCaptured(false);
            m_cursorCaptured = false;
        }
    }

    if (m_console.isOpen()) {
        for (unsigned int codepoint : input.typedCharacters()) {
            m_console.handleCharacter(codepoint);
        }
        if (input.keyPressed(Key::Backspace)) m_console.handleKey(Key::Backspace);
        if (input.keyPressed(Key::Enter)) m_console.handleKey(Key::Enter);
        return;
    }

    if (!m_cursorCaptured && input.mousePressed(0) && !m_window.isHeadless()) {
        m_window.setCursorCaptured(true);
        m_cursorCaptured = true;
    }

    if (input.keyPressed(Key::F1)) {
        const QualityPreset* preset = qualityPresetByName("LOW");
        std::string error;
        if (preset) adoptPreset(*preset);
    }
    if (input.keyPressed(Key::F2)) {
        const QualityPreset* preset = qualityPresetByName("MEDIUM");
        std::string error;
        if (preset) adoptPreset(*preset);
    }
    if (input.keyPressed(Key::F3)) {
        const QualityPreset* preset = qualityPresetByName("HIGH");
        std::string error;
        if (preset) adoptPreset(*preset);
    }
    if (input.keyPressed(Key::F4)) {
        m_showDebugOverlay = !m_showDebugOverlay;
        saveSettings();
    }
    if (input.keyPressed(Key::F11)) {
        m_window.setFullscreen(!m_window.fullscreen());
    }
    if (input.keyPressed(Key::F12)) {
        captureScreenshot("screenshot");
    }

    if (kCombatEnabled) {
        if (input.keyPressed(Key::R) && m_arsenal.startReload()) m_audio.play(SoundId::Reload, 0.6f);
        if (input.keyPressed(Key::Digit1)) m_arsenal.equipById("pistol");
        if (input.keyPressed(Key::Digit2)) m_arsenal.equipById("rifle");
        if (input.keyPressed(Key::Digit3)) m_arsenal.equipById("smg");
        if (input.keyPressed(Key::Digit4)) m_arsenal.equipById("shotgun");
        if (input.keyPressed(Key::Digit5)) m_arsenal.equipById("sniper");
        if (input.keyPressed(Key::Digit6)) m_arsenal.equipById("machinegun");
        if (input.keyPressed(Key::Digit7)) m_arsenal.equipById("knife");
        if (input.keyPressed(Key::Q)) m_arsenal.cycleWeapon(-1);
        if (input.keyPressed(Key::E)) {
            // Picking a weapon up comes first: it is the thing he is looking at.
            if (!pickUpWeapon() && !canUseBomb()) m_arsenal.cycleWeapon(1);
        }
        if (input.keyPressed(Key::G) && m_playerAlive && m_bombCarrier == -1)
            dropBombAt(m_player.feetPosition());
        if (input.mousePressed(0) && !m_buyMenuOpen) m_triggerEdge = true;
        if (input.keyPressed(Key::F)) m_smokeThrowEdge = true;
        if (input.keyPressed(Key::V)) m_flashThrowEdge = true;

        // Buy menu: only during the buy phase, and it pauses nothing else.
        if (m_round.phase() == RoundPhase::Buy) {
            if (input.keyPressed(Key::B)) m_buyMenuOpen = !m_buyMenuOpen;
            const int count = static_cast<int>(m_buyMenu.itemCount());
            if (m_buyMenuOpen && count > 0) {
                m_buyIndex = std::clamp(m_buyIndex, 0, count - 1);
                if (input.keyPressed(Key::Right) || input.keyPressed(Key::D))
                    m_buyIndex = (m_buyIndex + 1) % count;
                if (input.keyPressed(Key::Left) || input.keyPressed(Key::A))
                    m_buyIndex = (m_buyIndex - 1 + count) % count;
                if (input.keyPressed(Key::Down) || input.keyPressed(Key::S))
                    m_buyIndex = (m_buyIndex + 4) % count;
                if (input.keyPressed(Key::Up) || input.keyPressed(Key::W))
                    m_buyIndex = (m_buyIndex - 4 + count * 2) % count;
                if (input.keyPressed(Key::Enter) || input.keyPressed(Key::Space))
                    buyItem(static_cast<std::size_t>(m_buyIndex));
                if (input.keyPressed(Key::Escape)) m_buyMenuOpen = false;

                // Mouse: hover selects, click buys.
                if (!m_window.isHeadless()) {
                    const float mx = static_cast<float>(input.mouseX());
                    const float my = static_cast<float>(input.mouseY());
                    for (const UiHit& hit : m_buyHits) {
                        if (mx >= hit.x && mx <= hit.x + hit.width && my >= hit.y &&
                            my <= hit.y + hit.height) {
                            m_buyIndex = hit.index;
                            if (input.mousePressed(0)) buyItem(static_cast<std::size_t>(hit.index));
                            break;
                        }
                    }
                }
            }
            for (int row = 0; row < 9; ++row) {
                const Key key = static_cast<Key>(static_cast<int>(Key::Digit1) + row);
                if (!input.keyPressed(key)) continue;
                if (row >= static_cast<int>(m_buyMenu.itemCount())) continue;
                m_buyIndex = row;
                buyItem(static_cast<std::size_t>(row));
            }
        } else {
            m_buyMenuOpen = false;
        }
    }

    if (m_cursorCaptured) {
        m_pendingLookX += static_cast<float>(input.mouseDeltaX());
        m_pendingLookY += static_cast<float>(input.mouseDeltaY());
        // A single absurd delta (a driver hiccup, a stuck cursor, a debugger
        // pause) must not be able to spin the view: cap the look applied per
        // frame at a value far above any real mouse movement.
        const float maxLookPerFrame = 450.0f;
        m_pendingLookX = clampf(m_pendingLookX, -maxLookPerFrame, maxLookPerFrame);
        m_pendingLookY = clampf(m_pendingLookY, -maxLookPerFrame, maxLookPerFrame);
    } else {
        m_pendingLookX = 0.0f;
        m_pendingLookY = 0.0f;
    }
    (void)frameDelta;
}


bool GameApp::updateWalkRoute(float stepSeconds) {
    if (m_walkFinished) return true;
    if (m_tourHoldRemaining > 0.0f) {
        m_tourHoldRemaining -= stepSeconds;
        const float turn = std::remainder(m_tourLookYaw - m_player.yaw(), 360.0f);
        m_player.setViewAngles(m_player.yaw() + std::clamp(turn, -22.0f * stepSeconds, 22.0f * stepSeconds), 0.0f);
        m_playerInput = {};
        m_walkSeconds += stepSeconds;
        return true;
    }
    if (m_walkSeconds > 72.0f) {
        m_walkFinished = true;
        SF_WARN("WALK_ROUTE_FAILED route=%s stuck at waypoint %zu after %.1f s at x=%.2f z=%.2f",
                m_walkRouteName.c_str(), m_walkIndex, static_cast<double>(m_walkSeconds),
                static_cast<double>(m_player.feetPosition().x), static_cast<double>(m_player.feetPosition().z));
        m_running = false;
        return true;
    }
    if (m_walkIndex >= m_walkWaypoints.size()) {
        m_walkFinished = true;
        SF_INFO("WALK_ROUTE_OK route=%s seconds=%.2f waypoints=%zu", m_walkRouteName.c_str(),
                static_cast<double>(m_walkSeconds), m_walkWaypoints.size());
        m_running = false;
        return true;
    }
    const glm::vec3 target = m_walkWaypoints[m_walkIndex];
    const glm::vec3 feet = m_player.feetPosition();
    glm::vec3 delta(target.x - feet.x, 0.0f, target.z - feet.z);
    const float distance = glm::length(delta);
    if (distance < 0.36f && std::abs(target.y - feet.y) < 0.27f) {
        SF_INFO("WALK_WAYPOINT %zu (%.1f, %.1f) at %.2f s", m_walkIndex,
                static_cast<double>(target.x), static_cast<double>(target.z),
                static_cast<double>(m_walkSeconds));
        if (m_walkRouteName == "tour") {
            switch (m_walkIndex) {
                case 0: m_tourHoldRemaining = 3.5f; m_tourLookYaw = -32.0f; break;
                case 2: m_tourArea = "A Short"; break;
                case 6: m_tourArea = "Site A"; m_tourHoldRemaining = 8.0f; m_tourLookYaw = -155.0f; break;
                case 9: m_tourArea = "Mid Crossing"; m_tourHoldRemaining = 8.0f; m_tourLookYaw = -104.0f; break;
                case 10: m_tourArea = "B Tunnel"; break;
                case 14: m_tourArea = "Site B"; m_tourHoldRemaining = 8.0f; m_tourLookYaw = 121.0f; break;
                case 17: m_tourArea = "Returns"; break;
                case 19: m_tourArea = "Defender Spawn"; m_tourHoldRemaining = 6.0f; m_tourLookYaw = -2.0f; break;
                default: break;
            }
        }
        ++m_walkIndex;
        return updateWalkRoute(stepSeconds);
    }
    if (distance > 1e-4f) delta /= distance;
    // Face the way the route goes, so the walk is a real player's walk.
    const float yaw = std::atan2(delta.z, delta.x) * 57.2957795f;
    const float turn = std::remainder(yaw - m_player.yaw(), 360.0f);
    m_player.setViewAngles(m_player.yaw() + std::clamp(turn, -150.0f * stepSeconds, 150.0f * stepSeconds), 0.0f);
    m_playerInput.wishDirection = delta;
    m_playerInput.sprint = false;
    m_playerInput.jump = false;
    m_playerInput.crouch = false;
    m_walkSeconds += stepSeconds;
    return true;
}


} // namespace sf
