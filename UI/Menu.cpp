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

// The menus and the heads-up display: what the player reads and clicks, kept
// away from the simulation and the round loop.

int GameApp::menuItemCount() const {
    switch (m_screen) {
        case Screen::MainMenu: return 4;
        case Screen::Settings: return 21;
        case Screen::Controls: return 1;
        case Screen::Paused: return 4;
        case Screen::MatchOver: return 2;
        case Screen::Playing:
        default: return 0;
    }
}

std::string GameApp::menuLabel(int index) const {
    switch (m_screen) {
        case Screen::MainMenu:
            switch (index) {
                case 0: return "PLAY";
                case 1: return "SETTINGS";
                case 2: return "CONTROLS";
                default: return "QUIT";
            }
        case Screen::Settings:
            switch (index) {
                case 0: return "Mouse sensitivity";
                case 1: return "Field of view";
                case 2: return "Volume";
                case 3: return "Quality preset";
                case 4: return "Bots per match";
                case 5: return "Debug overlay";
                case 6: return "V-Sync";
                case 7: return "Bot difficulty";
                case 8: return "Shadow quality";
                case 9: return "Texture filtering";
                case 10: return "Lighting quality";
                case 11: return "Fog";
                case 12: return "Render distance";
                case 13: return "MSAA (restart)";
                case 14: return "Render scale";
                case 15: return "Particle quality";
                case 16: return "Effects quality";
                case 17: return "Game mode";
                case 18: return "Match length";
                case 19: return "Map (restart)";
                default: return "BACK";
            }
        case Screen::Controls: return "BACK";
        case Screen::Paused:
            switch (index) {
                case 0: return "RESUME";
                case 1: return "SETTINGS";
                case 2: return "CONTROLS";
                default: return "QUIT TO MENU";
            }
        case Screen::MatchOver:
            return index == 0 ? "PLAY AGAIN" : "QUIT TO MENU";
        default: return std::string();
    }
}

std::string GameApp::menuValue(int index) const {
    if (m_screen != Screen::Settings) return std::string();
    char buffer[64];
    switch (index) {
        case 0:
            std::snprintf(buffer, sizeof(buffer), "%.2f deg/px", m_sensitivity);
            return buffer;
        case 1:
            std::snprintf(buffer, sizeof(buffer), "%.0f", m_fieldOfView);
            return buffer;
        case 2:
            std::snprintf(buffer, sizeof(buffer), "%.0f%%", m_volume * 100.0f);
            return buffer;
        case 3: return m_presetName;
        case 4:
            std::snprintf(buffer, sizeof(buffer), "%d", static_cast<int>(m_bots.size()));
            return buffer;
        case 5: return m_showDebugOverlay ? "ON" : "OFF";
        case 6: return m_window.vsyncEnabled() ? "ON" : "OFF";
        case 7: return difficultyName(m_difficulty);
        case 8: return describeShadowQuality(m_graphics);
        case 9: return m_graphics.anisotropy ? "ANISO" : "BILINEAR";
        case 10:
            std::snprintf(buffer, sizeof(buffer), "%d", m_graphics.pointLights);
            return buffer;
        case 11: return m_graphics.fog ? "ON" : "OFF";
        case 12:
            std::snprintf(buffer, sizeof(buffer), "%.0f m", m_graphics.renderDistance);
            return buffer;
        case 13:
            std::snprintf(buffer, sizeof(buffer), "%dx", m_options.msaa);
            return buffer;
        case 14:
            std::snprintf(buffer, sizeof(buffer), "%.0f%%", m_graphics.renderScale * 100.0f);
            return buffer;
        case 15:
            return m_graphics.particleQuality == 0 ? "LOW"
                   : m_graphics.particleQuality == 1 ? "MEDIUM" : "HIGH";
        case 16:
            return m_graphics.effectsQuality == 0 ? "LOW"
                   : m_graphics.effectsQuality == 1 ? "MEDIUM" : "HIGH";
        case 17: return gameModeName(m_mode);
        case 18:
            std::snprintf(buffer, sizeof(buffer), "%d min", m_matchMinutes);
            return buffer;
        case 19: {
            const int index = mapIndexOf(m_mapId);
            return index >= 0 ? mapAt(index).name : m_mapId;
        }
        default: return std::string();
    }
}

std::string GameApp::describeShadowQuality(const GraphicsControls& controls) {
    if (!controls.shadows) return "OFF";
    return std::to_string(controls.shadowMapSize);
}

void GameApp::applyGraphicsControls() {
    QualityPreset preset;
    preset.name = m_presetName;
    preset.shadows = m_graphics.shadows;
    preset.shadowMapSize = m_graphics.shadowMapSize;
    preset.fog = m_graphics.fog;
    preset.maxPointLights = m_graphics.pointLights;
    preset.anisotropy = m_graphics.anisotropy;
    std::string error;
    if (!m_renderer.applyPreset(preset, &error)) {
        SF_WARN("Could not apply the graphics controls: %s", error.c_str());
    }
    m_camera.setPerspective(m_fieldOfView, m_window.aspect(), 0.05f, m_graphics.renderDistance);
    if (!m_renderer.setRenderScale(m_graphics.renderScale, &error)) {
        SF_WARN("Could not set the render scale: %s", error.c_str());
    }
}

void GameApp::adoptPreset(const QualityPreset& preset) {
    m_presetName = preset.name;
    m_graphics.shadows = preset.shadows;
    m_graphics.shadowMapSize = preset.shadowMapSize;
    m_graphics.pointLights = preset.maxPointLights;
    m_graphics.fog = preset.fog;
    m_graphics.anisotropy = preset.anisotropy;
    m_graphics.renderScale = preset.renderScale;
    m_graphics.particleQuality = preset.particleQuality;
    m_graphics.effectsQuality = preset.effectsQuality;
    applyGraphicsControls();
}

void GameApp::adjustMenuItem(int index, int direction) {
    if (m_screen != Screen::Settings || direction == 0) return;
    const float step = static_cast<float>(direction);
    switch (index) {
        case 0:
            m_sensitivity = clampf(m_sensitivity + step * 0.02f, 0.05f, 2.0f);
            break;
        case 1:
            m_fieldOfView = clampf(m_fieldOfView + step * 2.0f, 60.0f, 110.0f);
            break;
        case 2:
            m_volume = clampf(m_volume + step * 0.05f, 0.0f, 1.0f);
            m_audio.setMasterVolume(m_volume);
            break;
        case 3: {
            static const char* names[3] = {"LOW", "MEDIUM", "HIGH"};
            int current = 1;
            for (int i = 0; i < 3; ++i) {
                if (m_renderer.preset().name == names[i]) current = i;
            }
            current = (current + direction + 3) % 3;
            if (const QualityPreset* preset = qualityPresetByName(names[current])) {
                adoptPreset(*preset);
            }
            break;
        }
        case 4: {
            const int count = std::clamp(static_cast<int>(m_bots.size()) + direction, 1, kMaxMatchBots);
            if (m_nav.valid() && m_round.phase() != RoundPhase::Live) { spawnBots(count); beginRoundSpawns(); }
            break;
        }
        case 5:
            m_showDebugOverlay = !m_showDebugOverlay;
            saveSettings();
            break;
        case 6:
            m_window.setVsync(!m_window.vsyncEnabled());
            break;
        case 7:
            m_difficulty = nextDifficulty(m_difficulty, direction);
            // Live bots take the new numbers at the next round, so a change
            // never lands mid-fight.
            if (m_nav.valid() && m_round.phase() != RoundPhase::Live) {
                spawnBots(static_cast<int>(m_bots.size()));
                beginRoundSpawns();
            }
            break;
        case 8: {
            // OFF, 512, 1024, 2048. Shadow quality is the single biggest lever on
            // this hardware, so it gets its own row rather than living only inside
            // the preset.
            static const int sizes[4] = {0, 512, 1024, 2048};
            int current = 0;
            for (int i = 0; i < 4; ++i) {
                if (m_graphics.shadows && m_graphics.shadowMapSize == sizes[i]) current = i;
            }
            current = (current + direction + 4) % 4;
            m_graphics.shadows = sizes[current] != 0;
            if (m_graphics.shadows) m_graphics.shadowMapSize = sizes[current];
            m_presetName = "CUSTOM";
            applyGraphicsControls();
            break;
        }
        case 9:
            m_graphics.anisotropy = !m_graphics.anisotropy;
            m_presetName = "CUSTOM";
            applyGraphicsControls();
            break;
        case 10: {
            static const int counts[3] = {2, 4, 8};
            int current = 0;
            for (int i = 0; i < 3; ++i) {
                if (m_graphics.pointLights == counts[i]) current = i;
            }
            current = (current + direction + 3) % 3;
            m_graphics.pointLights = counts[current];
            m_presetName = "CUSTOM";
            applyGraphicsControls();
            break;
        }
        case 11:
            m_graphics.fog = !m_graphics.fog;
            m_presetName = "CUSTOM";
            applyGraphicsControls();
            break;
        case 12: {
            static const float distances[3] = {200.0f, 400.0f, 600.0f};
            int current = 1;
            for (int i = 0; i < 3; ++i) {
                if (std::fabs(m_graphics.renderDistance - distances[i]) < 1.0f) current = i;
            }
            current = (current + direction + 3) % 3;
            m_graphics.renderDistance = distances[current];
            m_presetName = "CUSTOM";
            applyGraphicsControls();
            break;
        }
        case 15:
            m_graphics.particleQuality = (m_graphics.particleQuality + direction + 3) % 3;
            m_presetName = "CUSTOM";
            break;
        case 16:
            m_graphics.effectsQuality = (m_graphics.effectsQuality + direction + 3) % 3;
            m_presetName = "CUSTOM";
            break;
        case 17:
            // A mode is a match setting: it takes effect on the next match rather
            // than in the middle of one.
            m_mode = m_mode == GameMode::Deathmatch ? GameMode::Defusal : GameMode::Deathmatch;
            saveSettings();
            if (m_round.phase() != RoundPhase::Live && m_nav.valid()) startMatch();
            break;
        case 18:
            m_matchMinutes = m_matchMinutes >= 15 ? 5 : m_matchMinutes + 5;
            saveSettings();
            if (m_round.phase() != RoundPhase::Live && m_nav.valid()) startMatch();
            break;
        case 19: {
            // Building a level mid-session is a restart in disguise, so the row
            // says so and the choice is stored for the next launch.
            const int count = mapCount();
            if (count <= 0) break;
            int index = mapIndexOf(m_mapId);
            index = index < 0 ? 0 : (index + direction + count) % count;
            m_mapId = mapAt(index).id;
            saveSettings();
            break;
        }
        case 14: {
            static const float scales[3] = {0.5f, 0.75f, 1.0f};
            int current = 2;
            for (int i = 0; i < 3; ++i) {
                if (std::fabs(m_graphics.renderScale - scales[i]) < 0.01f) current = i;
            }
            current = (current + direction + 3) % 3;
            m_graphics.renderScale = scales[current];
            m_presetName = "CUSTOM";
            applyGraphicsControls();
            break;
        }
        case 13: {
            static const int counts[3] = {0, 2, 4};
            int current = 0;
            for (int i = 0; i < 3; ++i) {
                if (m_options.msaa == counts[i]) current = i;
            }
            current = (current + direction + 3) % 3;
            m_options.msaa = counts[current];
            break;
        }
        default:
            break;
    }
    saveSettings();
    m_audio.play(SoundId::Purchase, 0.35f);
}

void GameApp::activateMenuItem(int index) {
    switch (m_screen) {
        case Screen::MainMenu:
            if (index == 0) {
                startMatch();
            } else if (index == 1) {
                setScreen(Screen::Settings);
            } else if (index == 2) {
                setScreen(Screen::Controls);
            } else {
                m_running = false;
            }
            break;
        case Screen::Settings:
            if (index == menuItemCount() - 1) setScreen(Screen::MainMenu);
            else adjustMenuItem(index, 1);
            break;
        case Screen::Controls:
            setScreen(Screen::MainMenu);
            break;
        case Screen::Paused:
            if (index == 0) {
                setScreen(Screen::Playing);
            } else if (index == 1) {
                setScreen(Screen::Settings);
            } else if (index == 2) {
                setScreen(Screen::Controls);
            } else {
                setScreen(Screen::MainMenu);
            }
            break;
        case Screen::MatchOver:
            if (index == 0) startMatch();
            else setScreen(Screen::MainMenu);
            break;
        default:
            break;
    }
    m_audio.play(SoundId::Purchase, 0.5f);
}

void GameApp::updateMenuInput() {
    Input& input = m_window.input();
    const int count = menuItemCount();
    if (count == 0) return;

    if (input.keyPressed(Key::Up) || input.keyPressed(Key::W)) {
        m_menuIndex = (m_menuIndex - 1 + count) % count;
    }
    if (input.keyPressed(Key::Down) || input.keyPressed(Key::S)) {
        m_menuIndex = (m_menuIndex + 1) % count;
    }
    if (input.keyPressed(Key::Left) || input.keyPressed(Key::A)) adjustMenuItem(m_menuIndex, -1);
    if (input.keyPressed(Key::Right) || input.keyPressed(Key::D)) adjustMenuItem(m_menuIndex, 1);
    if (input.keyPressed(Key::Enter) || input.keyPressed(Key::Space)) activateMenuItem(m_menuIndex);

    // Mouse: the row under the cursor is selected, a click activates it. The
    // rectangles come from the last drawn frame, so the hit test cannot drift
    // away from the layout.
    if (!m_window.isHeadless()) {
        const float x = static_cast<float>(input.mouseX());
        const float y = static_cast<float>(input.mouseY());
        for (const UiHit& hit : m_menuHits) {
            if (x >= hit.x && x <= hit.x + hit.width && y >= hit.y && y <= hit.y + hit.height) {
                m_menuIndex = hit.index;
                break;
            }
        }
        if (input.mousePressed(0)) {
            for (const UiHit& hit : m_menuHits) {
                if (x >= hit.x && x <= hit.x + hit.width && y >= hit.y && y <= hit.y + hit.height) {
                    m_menuIndex = hit.index;
                    activateMenuItem(hit.index);
                    break;
                }
            }
        }
    }
}


void GameApp::drawMenu() {
    const int width = m_renderer.viewportWidth();
    const int height = m_renderer.viewportHeight();
    if (width <= 0 || height <= 0) return;
    const int count = menuItemCount();
    if (count == 0) return;

    const UiTheme theme = UiTheme::fromHeight(height);
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);
    const float margin = theme.px(48.0f);

    // One flat wash behind the panels. No blur, no animated backdrop: this has
    // to stay cheap on a card with no real GPU.
    m_overlay.drawRect(0.0f, 0.0f, w, h, glm::vec4(0.02f, 0.025f, 0.035f, 0.82f));

    const char* title = "STRIKEFORCE";
    const char* subtitle = m_mode == GameMode::Deathmatch ? "TACTICAL DEATHMATCH"
                                                         : "TACTICAL DEFUSAL";
    if (m_screen == Screen::Settings) {
        title = "SETTINGS";
        subtitle = "";
    } else if (m_screen == Screen::Controls) {
        title = "CONTROLS";
        subtitle = "KEYBOARD AND MOUSE";
    } else if (m_screen == Screen::Paused) {
        title = "PAUSED";
        subtitle = "MATCH SUSPENDED";
    } else if (m_screen == Screen::MatchOver) {
        title = "MATCH OVER";
        if (m_mode == GameMode::Deathmatch) {
            subtitle = m_round.matchWinner() == 0 ? "VICTORY" : "DEFEAT";
        } else {
            subtitle = m_round.playerScore() > m_round.opponentScore() ? "VICTORY" : "DEFEAT";
        }
    }
    uiTitle(m_overlay, theme, margin, theme.px(58.0f), title, subtitle);

    // The tab row that used to sit here grouped rows the list never filtered, so
    // clicking a tab did nothing. It comes back when the list is filtered by
    // group; until then the settings page is one honest list.
    const float listWidth = std::min(theme.px(420.0f), w * 0.42f);
    const float columnGap = theme.px(18.0f);
    const float sideX = margin + listWidth + columnGap;
    const float sideWidth = w - sideX - margin;
    const float top = theme.px(148.0f);
    const float rowGap = theme.px(4.0f);

    m_menuHits.clear();

    if (m_screen == Screen::Controls) {
        const float bindingsHeight = drawBindings(theme, margin, top, w - margin * 2.0f);
        const float backY = top + bindingsHeight + theme.px(18.0f);
        const float rowHeight = uiRow(m_overlay, theme, margin, backY, listWidth, "BACK", "",
                                      UiState::Selected);
        m_menuHits.push_back({margin, backY, listWidth, rowHeight, 0});
        const float hintWidth = m_overlay.measureTextWidth("ENTER OR CLICK TO GO BACK", theme.px(0.75f));
        uiText(m_overlay, theme, (w - hintWidth) * 0.5f, h - theme.px(52.0f), theme.textFaint,
               "ENTER OR CLICK TO GO BACK", 0.66f);
        return;
    }

    // Rows shrink to fit the window rather than running off the bottom of it: the
    // settings list outgrew a 720p screen when the individual graphics controls
    // were added, and rows past the fold would be unreachable.
    float rowHeightBase = theme.px(44.0f);
    float rowGapBase = rowGap;
    {
        const float available = std::max(theme.px(200.0f), h - top - theme.px(96.0f));
        if (static_cast<float>(count) * (rowHeightBase + rowGapBase) > available && count > 0) {
            rowGapBase = theme.px(2.0f);
            // The floor is low enough that the settings list, now 21 rows with
            // the mode, the match length and the map, still clears the hint line
            // at the bottom of a 720p window.
            rowHeightBase = std::max(theme.px(18.0f),
                                     (available - static_cast<float>(count) * rowGapBase) /
                                         static_cast<float>(count));
        }
    }
    const float listHeight =
        theme.px(28.0f) + static_cast<float>(count) * (rowHeightBase + rowGapBase);
    // The context panel is never shorter than its own content.
    const float sideHeight = std::max(listHeight, theme.px(m_screen == Screen::MatchOver ? 210.0f : 420.0f));
    uiPanel(m_overlay, theme, margin, top, listWidth, listHeight);

    float y = top + theme.px(14.0f);
    for (int i = 0; i < count; ++i) {
        const UiState state = i == m_menuIndex ? UiState::Selected : UiState::Normal;
        const float rowHeight = uiRow(m_overlay, theme, margin + theme.px(8.0f), y,
                                      listWidth - theme.px(16.0f), menuLabel(i), menuValue(i), state,
                                      rowHeightBase);
        m_menuHits.push_back({margin + theme.px(8.0f), y, listWidth - theme.px(16.0f), rowHeight, i});
        y += rowHeight + rowGapBase;
    }

    // Context panel: what the highlighted row means, or what the match looks like.
    uiPanel(m_overlay, theme, sideX, top, sideWidth, sideHeight, theme.px(30.0f));
    const float innerX = sideX + theme.px(18.0f);
    const float innerWidth = sideWidth - theme.px(36.0f);
    float innerY = top + theme.px(44.0f);

    const auto stat = [&](const char* label, const std::string& value) {
        uiStatLine(m_overlay, theme, innerX, innerY, innerWidth, label, value);
        innerY += theme.px(24.0f);
    };
    const auto paragraph = [&](const std::vector<std::string>& lines) {
        for (const std::string& line : lines) {
            uiText(m_overlay, theme, innerX, innerY, theme.textDim, line, 0.72f);
            innerY += theme.px(20.0f);
        }
    };

    if (m_screen == Screen::MainMenu) {
        uiSectionLabel(m_overlay, theme, innerX, innerY, innerWidth, "MATCH");
        innerY += theme.px(28.0f);
        stat("MODE", gameModeName(m_mode));
        {
            const int mapIndex = mapIndexOf(m_mapId);
            stat("MAP", mapIndex >= 0 ? mapAt(mapIndex).name : std::string(m_mapId));
        }
        if (m_mode == GameMode::Deathmatch) {
            char length[32];
            const int minutes = static_cast<int>(m_round.config().matchSeconds) / 60;
            const int seconds = static_cast<int>(m_round.config().matchSeconds) % 60;
            std::snprintf(length, sizeof(length), "%d:%02d", minutes, seconds);
            stat("BODIES", std::to_string(1 + m_bots.size()));
            stat("MATCH LENGTH", length);
            stat("RESPAWN", "ON DEATH");
        } else {
            stat("SQUADS", "5 V 5");
            stat("ROUNDS", "FIRST TO 7");
            stat("SIDES SWITCH", "AFTER 6");
        }
        innerY += theme.px(10.0f);
        if (m_mode == GameMode::Deathmatch) {
            paragraph({"Free for all against the bots, every body",
                       "its own side. Respawn on death, the clock",
                       "ends the match."});
        } else {
            paragraph({"You start on the attack, carrying the bomb.",
                       "G drops it, E plants it. After six rounds",
                       "the sides switch and you defend."});
        }
        innerY += theme.px(6.0f);
        uiSectionLabel(m_overlay, theme, innerX, innerY, innerWidth, "YOUR SETUP");
        innerY += theme.px(28.0f);
        stat("QUALITY", m_renderer.preset().name);
        stat("BOTS", std::to_string(m_bots.size()));
        stat("BOT DIFFICULTY", difficultyName(m_difficulty));
        stat("DEBUG OVERLAY", m_showDebugOverlay ? "ON" : "OFF");
    } else if (m_screen == Screen::Settings) {
        uiSectionLabel(m_overlay, theme, innerX, innerY, innerWidth, menuLabel(m_menuIndex));
        innerY += theme.px(28.0f);
        switch (m_menuIndex) {
            case 0:
                paragraph({"How far the view turns for each pixel of",
                           "mouse movement. Higher is faster."});
                break;
            case 1:
                paragraph({"Vertical field of view in degrees.",
                           "Wider shows more, and costs a little more to",
                           "draw on a slow card."});
                break;
            case 2:
                paragraph({"Master volume for every sound in the game."});
                break;
            case 3:
                paragraph({"LOW is built for a weak card: fewer",
                           "shadows and effects. HIGH adds detail."});
                break;
            case 4:
                paragraph({"How many bots fill the match. They split",
                           "into two squads; 9 makes it five a side.",
                           "Only changes between rounds."});
                break;
            case 5:
                paragraph({"Shows frame time, draw calls, bot states",
                           "and tracer lines over the match. Off is the",
                           "normal view. F4 toggles it mid-round."});
                break;
            case 6:
                paragraph({"Locks the frame rate to the monitor.",
                           "Leave it on unless the game feels heavy."});
                break;
            case 7:
                paragraph({"How fast the bots see you, how quickly they",
                           "react and how well they shoot. RECRUIT is",
                           "for a first match; ELITE punishes standing",
                           "in the open. Takes effect next round."});
                break;
            case 8:
                paragraph({"The shadow pass, the biggest cost on this",
                           "hardware. OFF is the safe setting for a card",
                           "like the GT 210."});
                break;
            case 9:
                paragraph({"ANISO keeps textures sharp at an angle and",
                           "costs a little fill rate. BILINEAR is cheaper."});
                break;
            case 10:
                paragraph({"How many dynamic lights are drawn per frame.",
                           "Two covers the muzzle flash and a site."});
                break;
            case 11:
                paragraph({"Distance haze. Off is a little cheaper and",
                           "makes the far walls harder to judge."});
                break;
            case 12:
                paragraph({"How far the world is drawn before it fades.",
                           "Shorter is cheaper and hides more of the map."});
                break;
            case 13:
                paragraph({"Multisampling. It applies on the next launch,",
                           "because the window is created with it."});
                break;
            case 14:
                paragraph({"Draws the scene smaller and scales it up.",
                           "Cheaper for a weak GPU, softer to look at. The",
                           "HUD stays sharp either way."});
                break;
            case 15:
                paragraph({"How many puffs a smoke cloud is built from.",
                           "LOW still hides you, it just looks coarser."});
                break;
            case 16:
                paragraph({"LOW drops the full-screen flash wash and the",
                           "muzzle flash. A flash still blinds the bots."});
                break;
            default:
                paragraph({"Return to the previous screen."});
                break;
        }
        innerY += theme.px(6.0f);
        uiSectionLabel(m_overlay, theme, innerX, innerY, innerWidth, "CURRENT");
        innerY += theme.px(28.0f);
        // Every setting the screen offers, taken from the same labels and values
        // the rows use, so the panel cannot fall behind the list again. Two
        // columns, because eighteen settings in one column ran off the panel.
        const int settingsRows = menuItemCount() - 1;   // the last row is BACK
        const float columnStep = innerWidth * 0.52f;
        const float rowStep = theme.px(22.0f);
        const float listTop = innerY;
        const int perColumn = (settingsRows + 1) / 2;
        for (int row = 0; row < settingsRows; ++row) {
            const int column = row < perColumn ? 0 : 1;
            const int indexInColumn = column == 0 ? row : row - perColumn;
            std::string label = menuLabel(row);
            std::transform(label.begin(), label.end(), label.begin(), [](unsigned char c) {
                return static_cast<char>(std::toupper(c));
            });
            uiStatLine(m_overlay, theme, innerX + columnStep * static_cast<float>(column),
                       listTop + rowStep * static_cast<float>(indexInColumn),
                       columnStep - theme.px(12.0f), label.c_str(), menuValue(row));
        }
        innerY = listTop + rowStep * static_cast<float>(perColumn);
    } else if (m_screen == Screen::Paused) {
        uiSectionLabel(m_overlay, theme, innerX, innerY, innerWidth, "MATCH");
        innerY += theme.px(28.0f);
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%d", m_round.roundNumber());
        stat("ROUND", buffer);
        std::snprintf(buffer, sizeof(buffer), "%d - %d", m_round.playerScore(), m_round.opponentScore());
        stat("SCORE", buffer);
        stat("YOUR SIDE", playerRole() == RoundManager::kAttackingTeam ? "ATTACK" : "DEFEND");
        std::snprintf(buffer, sizeof(buffer), "$%d", m_playerMoney);
        stat("WALLET", buffer);
        const float clock = std::max(0.0f, m_round.timeRemaining());
        std::snprintf(buffer, sizeof(buffer), "%d:%02d", static_cast<int>(clock) / 60,
                      static_cast<int>(clock) % 60);
        stat(roundPhaseName(m_round.phase()), buffer);
        innerY += theme.px(6.0f);
        uiSectionLabel(m_overlay, theme, innerX, innerY, innerWidth, "KIT");
        innerY += theme.px(28.0f);
        stat("WEAPON", m_arsenal.current().displayName);
        std::snprintf(buffer, sizeof(buffer), "%d / %d", m_arsenal.magazineAmmo(),
                      m_arsenal.reserveAmmo());
        stat("AMMO", buffer);
        stat("ARMOUR", m_playerArmour > 0.0f ? "KEVLAR" : "NONE");
        int botsAlive = 0;
        for (const Bot& bot : m_bots) {
            if (bot.alive()) ++botsAlive;
        }
        stat("BOTS ALIVE", std::to_string(botsAlive));
    } else {
        uiSectionLabel(m_overlay, theme, innerX, innerY, innerWidth, "RESULT");
        innerY += theme.px(28.0f);
        char buffer[64];
        if (m_mode == GameMode::Deathmatch) {
            // A deathmatch is scored in kills, not rounds: yours, the winner's
            // and what the whole match came to.
            stat("YOUR KILLS", std::to_string(m_round.kills(0)));
            stat("WINNER", m_round.matchWinner() == 0 ? "YOU"
                                                      : "BOT " + std::to_string(m_round.matchWinner() - 1));
            stat("WINNING KILLS", std::to_string(m_round.leaderKills()));
            stat("KILLS IN MATCH", std::to_string(m_round.totalKills()));
        } else {
            std::snprintf(buffer, sizeof(buffer), "%d - %d", m_round.playerScore(),
                          m_round.opponentScore());
            stat("FINAL SCORE", buffer);
            stat("OUTCOME", m_round.playerScore() > m_round.opponentScore() ? "YOU WON"
                              : m_round.playerScore() < m_round.opponentScore() ? "YOU LOST"
                                                                                : "DRAW");
            stat("ROUNDS PLAYED", std::to_string(m_round.roundNumber() - 1));
        }
        innerY += theme.px(10.0f);
        paragraph(m_mode == GameMode::Deathmatch
                      ? std::vector<std::string>{"Play again starts a fresh match with the",
                                                 "same settings and a full clock."}
                      : std::vector<std::string>{"Play again starts a fresh match with the",
                                                 "same settings, back on the attacking side."});
    }

    const char* hint = m_screen == Screen::Settings
                           ? "UP / DOWN CHOOSE      LEFT / RIGHT CHANGE      ENTER CONFIRM"
                           : "UP / DOWN CHOOSE      ENTER SELECT      OR USE THE MOUSE";
    const float hintWidth = m_overlay.measureTextWidth(hint, theme.px(0.75f));
    uiText(m_overlay, theme, (w - hintWidth) * 0.5f, h - theme.px(52.0f), theme.textFaint, hint, 0.66f);
}

float GameApp::drawBindings(const UiTheme& theme, float x, float y, float width) {
    struct Binding {
        const char* key;
        const char* action;
    };
    const Binding movement[] = {
        {"W A S D", "MOVE"},        {"SHIFT", "SPRINT"},        {"SPACE", "JUMP"},
        {"CTRL / C", "CROUCH"},     {"MOUSE", "LOOK"},          {"LEFT MOUSE", "FIRE"},
    };
    const Binding combat[] = {
        {"R", "RELOAD"},            {"1 - 7", "WEAPON SLOT"},   {"Q / E", "NEXT / PREVIOUS"},
        {"E", "PICK UP / PLANT / DEFUSE"},                     {"G", "DROP THE BOMB"},
        {"F", "THROW SMOKE"},       {"V", "THROW FLASH"},
        {"B", "BUY MENU (BUY PHASE)"},
    };
    const Binding system[] = {
        {"F1", "QUALITY LOW"},   {"F2", "QUALITY MEDIUM"}, {"F3", "QUALITY HIGH"},
        {"F4", "DEBUG OVERLAY"}, {"F11", "FULLSCREEN"},    {"F12", "SCREENSHOT"},
    };

    const float gap = theme.px(18.0f);
    const float panelWidth = (width - gap * 2.0f) / 3.0f;
    const Binding* groups[3] = {movement, combat, system};
    const char* headers[3] = {"MOVEMENT", "WEAPONS AND GRENADES", "SYSTEM"};
    const int counts[3] = {6, 8, 6};
    int tallest = 0;
    for (int group = 0; group < 3; ++group) tallest = std::max(tallest, counts[group]);
    const float panelHeight = theme.px(46.0f) + static_cast<float>(tallest) * theme.px(44.0f) +
                              theme.px(16.0f);

    for (int group = 0; group < 3; ++group) {
        const float panelX = x + static_cast<float>(group) * (panelWidth + gap);
        uiPanel(m_overlay, theme, panelX, y, panelWidth, panelHeight, theme.px(30.0f));
        uiSectionLabel(m_overlay, theme, panelX + theme.px(16.0f), y + theme.px(9.0f),
                       panelWidth - theme.px(32.0f), headers[group]);
        float rowY = y + theme.px(46.0f);
        // The action column clears the widest key chip in this group, so a long
        // chord like CTRL / C can never run into the action text.
        float widestChip = 0.0f;
        for (int i = 0; i < counts[group]; ++i) {
            widestChip = std::max(widestChip, uiChipWidth(m_overlay, theme, groups[group][i].key));
        }
        const float actionX = panelX + theme.px(16.0f) + widestChip + theme.px(14.0f);
        for (int i = 0; i < counts[group]; ++i) {
            uiChip(m_overlay, theme, panelX + theme.px(16.0f), rowY, groups[group][i].key,
                   theme.accent, false);
            m_overlay.drawTextShadowed(actionX, rowY + theme.px(5.0f), theme.text,
                                       groups[group][i].action, theme.px(0.75f));
            rowY += theme.px(44.0f);
        }
    }
    return panelHeight;
}


} // namespace sf
