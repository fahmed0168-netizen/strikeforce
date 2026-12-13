#include "GameApp.h"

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
#include "Game/MapBuilder.h"
#include "Game/ImportedWeapon.h"
#include "Game/BotLoadout.h"
#include "Game/BombPlan.h"
#include "Graphics/Texture.h"

namespace sf {
namespace {

constexpr float kMinSensitivity = 0.05f;
constexpr float kMaxSensitivity = 2.0f;
constexpr float kMinFieldOfView = 60.0f;
constexpr float kMaxFieldOfView = 110.0f;

// Milestone 3 combat can be compiled out so a build can ship the earlier
// milestone's behaviour unchanged.
#if defined(SF_ENABLE_COMBAT)
constexpr bool kCombatEnabled = (SF_ENABLE_COMBAT != 0);
/// One place for the build's name, so the debug overlay cannot drift behind the
/// release it ships in.
constexpr const char* kVersionLabel = SF_VERSION_DISPLAY;

/// The direction the player is looking, from the player's own angles rather than
/// the interpolated camera: a throw and a flash check both need where the eyes
/// actually point this step.
glm::vec3 viewForward(float yawDegrees, float pitchDegrees) {
    const float yaw = radiansf(yawDegrees);
    const float pitch = radiansf(pitchDegrees);
    return glm::normalize(glm::vec3(std::cos(yaw) * std::cos(pitch), std::sin(pitch),
                                    std::sin(yaw) * std::cos(pitch)));
}
constexpr int kBotCount = 9;
constexpr int kLineupCount = 14;
constexpr int kPlayerTeam = 0;
#else
constexpr bool kCombatEnabled = true;
constexpr int kBotCount = 9;
constexpr int kLineupCount = 14;
constexpr int kPlayerTeam = 0;
#endif
constexpr int kMaxMatchBots = 9;
/// Handle the shot resolver reports when a bot's bullet reaches the player.
/// Bots report their own index, so the player needs a value none of them use.
constexpr int kPlayerHitHandle = -2;
/// Remote players' bodies are addressed in the same hit list as the host and the
/// bots; the base keeps their ids clear of the bot indices.
constexpr int kRemoteHitHandleBase = 1000;

std::string formatFloat(float value, int decimals = 1) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, static_cast<double>(value));
    return buffer;
}

} // namespace

bool GameApp::initialize(const AppOptions& options) {
    m_options = options;

    // The settings file has to be read before the window and the renderer exist,
    // because MSAA is a window-creation parameter and the preset sizes the shadow
    // map: a persisted graphics choice that only applied on a later frame would be
    // a setting that does not work.
    m_settingsPath = fsutil::joinPath(fsutil::executableDirectory(), "strikeforce.cfg");
    int savedMsaa = options.msaa;
    std::string savedPreset = options.qualityPreset;
    const bool settingsFound =
        !options.benchmarkFiveVsFive && readGraphicsSettings(&savedMsaa, &savedPreset);

    WindowConfig config;
    config.width = options.width;
    config.height = options.height;
    config.title = kCombatEnabled ? SF_VERSION_DISPLAY : "STRIKEFORCE - Milestone 2";
    config.vsync = options.vsync && !options.benchmarkFiveVsFive;
    config.msaaSamples = options.benchmarkFiveVsFive ? 0 : std::clamp(savedMsaa, 0, 4);
    config.fullscreen = options.fullscreen;

    std::string error;
    if (!m_window.create(config, &error)) {
        SF_ERROR("Window creation failed: %s", error.c_str());
        return false;
    }
    if (options.benchmarkFiveVsFive) m_window.setVsync(false);
    SF_INFO("Window created: %dx%d (headless=%s)", m_window.width(), m_window.height(),
            m_window.isHeadless() ? "yes" : "no");
    // The reported configuration has to be the one in use, including the defaults
    // nobody typed: this build had a help text claiming MEDIUM while the
    // application asked for HIGH.
    SF_INFO("Graphics: preset %s, MSAA %dx requested (%s)", savedPreset.c_str(),
            config.msaaSamples,
            settingsFound ? "from settings file" : "built-in defaults");

    if (!m_renderer.init(m_window, &error)) {
        SF_ERROR("Renderer initialisation failed: %s", error.c_str());
        return false;
    }
    if (!m_overlay.init(&error)) {
        SF_ERROR("Overlay initialisation failed: %s", error.c_str());
        return false;
    }

    // The benchmark measures whatever preset was asked for, so a preset comparison
    // is possible; it defaults to LOW like everything else.
    const QualityPreset* preset = qualityPresetByName(savedPreset);
    if (!preset) {
        SF_WARN("Unknown quality preset '%s'; available: %s", savedPreset.c_str(),
                qualityPresetNames().c_str());
        preset = qualityPresetByName("LOW");
    }
    if (preset) adoptPreset(*preset);

    BombSites bombSites;
    const SpawnPoint spawn =
        kCombatEnabled ? buildBombMap(m_scene, m_renderer.resources(), m_world,
                                      m_renderer.preset().anisotropy, &m_arenaHandles, &bombSites)
                       : buildTestArena(m_scene, m_renderer.resources(), m_world,
                                        m_renderer.preset().anisotropy, &m_arenaHandles);
    m_spawnPoint = spawn;
    m_bombSites = bombSites;

    if (kCombatEnabled) {
        if (!m_weaponDatabase.loadDefault(&error)) {
            SF_ERROR("Weapon data could not be loaded: %s", error.c_str());
            return false;
        }
        m_arsenal.reset(m_weaponDatabase);
        m_arsenal.equipById("rifle");
        m_buyMenu.build(m_weaponDatabase);
        buildHeldWeapons();
        m_characterMeshes = CharacterModel::makeMeshes(m_renderer.resources());
        {
            std::string characterError;
            if (m_importedCharacter.load(m_scene, m_renderer.resources(),
                                         fsutil::assetPath("Models/soldier.glb"), &characterError)) {
                m_useImportedCharacter = true;
                SF_INFO("Character: imported soldier in use for every bot");
            } else {
                SF_WARN("Character: imported soldier unavailable (%s), keeping the built-in rig",
                        characterError.c_str());
            }
        }
        const glm::vec3 colours[] = {{0.30f, 0.36f, 0.34f}, {0.49f, 0.42f, 0.32f}, {0.19f, 0.21f, 0.23f}};
        for (std::size_t i = 0; i < 3; ++i) {
            Material uniform;
            uniform.albedoTexture = m_renderer.resources().addTexture(
                textures::sandbag(128, 299u, colours[i]), false);
            uniform.roughness = 0.97f;
            uniform.specular = 0.08f;
            m_uniforms[i] = m_scene.addMaterial(uniform);
        }

        m_combat.buildTargets(m_scene, m_arenaHandles.boxMesh, m_arenaHandles.targetMaterial,
                              {glm::vec3(-9.0f, 0.0f, 12.0f), glm::vec3(-12.0f, 0.0f, 14.0f),
                               glm::vec3(-15.0f, 0.0f, 11.0f), glm::vec3(-11.0f, 0.0f, 17.0f)});

        if (!m_lines.init(&error)) {
            SF_ERROR("Line renderer initialisation failed: %s", error.c_str());
            return false;
        }

        if (!m_smoke.init(&error)) {
            SF_ERROR("Smoke renderer initialisation failed: %s", error.c_str());
            return false;
        }

        if (!m_nav.build(m_world, 0.75f, m_player.capsule())) {
            SF_WARN("Bots disabled: the navigation mesh could not be baked");
        } else {
            m_characterLineup = !options.benchmarkFiveVsFive && options.characterLineup && m_useImportedCharacter;
            if (m_characterLineup) {
                // Put the camera behind the rows and square to them: at the spawn's
                // angled view the row ran out of frame. The spawn point is what the
                // round reset uses, so it is the spawn point that moves.
                m_lineupSpot = findLineupSpot();
                m_spawnPoint.feetPosition =
                    glm::vec3(m_lineupSpot.x, m_lineupSpot.y, m_lineupSpot.z + 12.0f);
                // The engine's forward is (cos yaw, 0, sin yaw), so facing the rows
                // twelve metres down -Z is yaw -90, not 0.
                m_spawnPoint.yawDegrees = -90.0f;
                m_spawnPoint.pitchDegrees = 0.0f;
                m_player.spawn(m_spawnPoint.feetPosition, m_spawnPoint.yawDegrees, 0.0f);
            }
            spawnBots(options.benchmarkFiveVsFive ? kMaxMatchBots : options.botCount >= 0 ? options.botCount
                                            : m_characterLineup ? kLineupCount : kBotCount);
        }

        // A seed makes a headless run repeatable, and a batch of seeds is the only
        // way a rate means anything: the bots' choices, the random walkable points
        // and the plan's jitter all come from these two generators.
        if (options.seed != 0u) {
            m_randomState = options.seed;
            for (std::size_t i = 0; i < m_bots.size(); ++i) {
                m_bots[i].setRandomSeed(options.seed * 2654435761u + static_cast<unsigned int>(i) + 1u);
            }
            SF_INFO("Seed: %u", options.seed);
        }

        m_bombEntity = m_scene.createEntity("bomb");
        Entity& bomb = m_scene.entity(m_bombEntity);
        bomb.transform.position = glm::vec3(0.0f, -200.0f, 0.0f);
        bomb.transform.scale = glm::vec3(0.42f, 0.24f, 0.30f);
        bomb.worldBoundsCenter = bomb.transform.position;
        bomb.worldBoundsRadius = 0.5f;
        // A dark case with a red lamp, so the objective reads as a bomb on the
        // ground rather than another crate.
        Material bombCase;
        bombCase.tint = glm::vec3(0.13f, 0.14f, 0.16f);
        bombCase.roughness = 0.42f;
        bombCase.specular = 0.55f;
        m_scene.setMesh(m_bombEntity, m_arenaHandles.boxMesh, m_scene.addMaterial(bombCase), true);
        bomb.transform.rotationDegrees = glm::vec3(0.0f, 22.0f, 0.0f);

        m_bombLampEntity = m_scene.createEntity("bomb-lamp");
        Entity& lamp = m_scene.entity(m_bombLampEntity);
        lamp.transform.position = glm::vec3(0.0f, -200.0f, 0.0f);
        lamp.transform.scale = glm::vec3(0.10f, 0.10f, 0.10f);
        lamp.worldBoundsCenter = lamp.transform.position;
        lamp.worldBoundsRadius = 0.2f;
        Material lampMaterial;
        lampMaterial.tint = glm::vec3(0.55f, 0.06f, 0.05f);
        lampMaterial.emissive = glm::vec3(2.4f, 0.25f, 0.12f);
        lampMaterial.roughness = 0.30f;
        m_bombLampMaterial = m_scene.addMaterial(lampMaterial);
        m_scene.setMesh(m_bombLampEntity, m_arenaHandles.boxMesh, m_bombLampMaterial, false);

        RoundConfig roundConfig;
        roundConfig.roundsToWin = 7;
        roundConfig.halftimeAfter = 6;
        m_round.reset(roundConfig);
        m_economy.reset(EconomyRules());
        m_playerMoney = EconomyRules().startingMoney;
        beginRoundSpawns();
        SF_INFO("Round 1: %s, %d attackers (you and %d allies) against %d defenders",
                roundPhaseName(m_round.phase()), 1 + m_allyCount, m_allyCount,
                static_cast<int>(m_bots.size()) - m_allyCount);
    }

    if (options.serverPort != 0 || !options.connectHost.empty()) {
        std::string netError;
        const unsigned short localPort = options.serverPort != 0 ? options.serverPort : 0;
        if (!m_net.open(localPort, &netError)) {
            SF_ERROR("Network: %s", netError.c_str());
            return false;
        }
        m_isServer = options.serverPort != 0;
        m_isClient = !m_isServer;
        if (m_isClient) {
            m_connectHost = options.connectHost;
            m_connectPort = options.connectPort;
            HelloMessage hello;
            m_net.sendTo(m_connectHost, m_connectPort, &hello, sizeof(hello));
            SF_INFO("Network: connecting to %s:%u", m_connectHost.c_str(), m_connectPort);
        } else {
            SF_INFO("Network: hosting on port %u", static_cast<unsigned>(options.serverPort));
        }
    }

    // Everything a support report needs, in one place: where the game looked for
    // its files, and what it actually found.
    {
        const std::string exeDir = fsutil::executableDirectory();
        const std::string root = fsutil::assetRoot();
        SF_INFO("Paths: executable directory '%s'", exeDir.c_str());
        SF_INFO("Paths: asset root '%s'%s", root.empty() ? "(none)" : root.c_str(),
                root.empty() ? " - using the data baked into the executable" : "");
    }

    {
        std::string audioError;
        if (m_audio.init(&audioError)) {
            m_audio.loadFromDirectory(fsutil::assetPath("Sounds"));
            m_audio.setMasterVolume(m_volume);
        } else {
            SF_WARN("Audio playback disabled: %s", audioError.c_str());
            m_audio.loadFromDirectory(fsutil::assetPath("Sounds"));
        }
    }

    if (!options.benchmarkFiveVsFive) loadSettings();
    if (!options.difficulty.empty()) m_difficulty = difficultyFromKey(options.difficulty);
    SF_INFO("Bot difficulty: %s", difficultyName(m_difficulty));

    m_player.configure(PlayerConfig());
    m_player.setWorld(&m_world);
    // The line-up moves the spawn point to a clear patch of floor so its frame
    // contains both rows, so this reads the spawn point rather than the map's own.
    m_player.spawn(m_spawnPoint.feetPosition, m_spawnPoint.yawDegrees, m_spawnPoint.pitchDegrees);
    m_previousEyePosition = m_player.eyePosition();
    m_previousYawDegrees = m_player.yaw();
    m_previousPitchDegrees = m_player.pitch();

    m_camera.setPerspective(m_fieldOfView, m_window.aspect(), 0.05f, 400.0f);
    m_camera.setPosition(m_player.eyePosition());
    m_camera.setAngles(m_player.yaw(), m_player.pitch());

    m_console.setCommandHandler(
        [this](const std::string& command, const std::string& arguments, std::string* output) {
            return executeConsoleCommand(command, arguments, output);
        });
    Log::addSink([this](const std::string& line) {
        if (m_console.isOpen()) m_console.addLine(line);
    });

    if (!m_window.isHeadless()) {
        m_window.setCursorCaptured(true);
        m_cursorCaptured = true;
    }

    SF_INFO("Settings: sensitivity %.3f deg/px, fov %.0f, preset %s (file: %s)", m_sensitivity,
            m_fieldOfView, m_presetName.c_str(), m_settingsPath.c_str());
    m_lastFrameSeconds = nowSeconds();
    SF_INFO(SF_VERSION_DISPLAY " ready. Controls: WASD move, mouse look, Shift sprint, "
            "Space jump, Ctrl/C crouch, left mouse fire, R reload, 1-7 weapon, Q/E cycle, "
            "F1-F3 quality, F4 debug, F11 fullscreen, F12 screenshot, ` console, Esc mouse.");
    return true;
}

void GameApp::shutdown() {
    if (m_isClient && m_net.isOpen()) {
        NetMessageHeader bye;
        bye.type = static_cast<std::uint8_t>(NetMessageType::Bye);
        m_net.sendTo(m_connectHost, m_connectPort, &bye, sizeof(bye));
    }
    if (!m_options.benchmarkFiveVsFive) saveSettings();
    m_audio.shutdown();
    if (kCombatEnabled) {
        m_lines.shutdown();
        m_smoke.shutdown();
    }
    m_overlay.shutdown();
    m_renderer.shutdown();
    m_window.destroy();
}

void GameApp::setScreen(Screen screen) {
    if ((screen == Screen::Settings || screen == Screen::Controls) &&
        m_screen != Screen::Settings && m_screen != Screen::Controls) {
        m_screenBeforeSettings = m_screen;
    }
    m_screen = screen;
    m_menuIndex = 0;
    const bool wantCursor = screen != Screen::Playing;
    if (!m_window.isHeadless()) {
        m_window.setCursorCaptured(!wantCursor);
        m_cursorCaptured = !wantCursor;
    }
    if (wantCursor) {
        m_pendingLookX = 0.0f;
        m_pendingLookY = 0.0f;
    }
}

void GameApp::startMatch() {
    const bool anySwapped = m_round.sidesSwapped();
    RoundConfig config;
    config.roundsToWin = 7;
    config.halftimeAfter = 6;
    m_round.reset(config);
    m_economy.reset(EconomyRules());
    m_playerMoney = EconomyRules().startingMoney;
    m_playerArmour = 0.0f;
    m_botKills = 0;
    m_roundSettled = false;
    m_bombPlantedThisRound = false;
    m_buyMenuOpen = false;
    if (m_nav.valid() && anySwapped) spawnBots(static_cast<int>(m_bots.size()));
    beginRoundSpawns();
    setScreen(Screen::Playing);
    m_audio.play(SoundId::RoundStart, 0.6f);
}

int GameApp::menuItemCount() const {
    switch (m_screen) {
        case Screen::MainMenu: return 4;
        case Screen::Settings: return 18;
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

void GameApp::simulate(double stepSeconds) {
    const auto profStart = std::chrono::steady_clock::now();
    struct ProfGuard {
        double* target;
        std::chrono::steady_clock::time_point start;
        ~ProfGuard() {
            *target += std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - start)
                           .count();
        }
    } profSim{&m_profSimMs, profStart};
    const float step = static_cast<float>(stepSeconds);
    const Input& input = m_window.input();

    if (m_options.netDemoWalk && m_isServer) {
        // A body the connected client can watch move. Ninety degrees a second at
        // walking speed is a circle about three metres across, so the host stays
        // where it spawned instead of wandering off the map.
        m_window.input().injectKey(Key::W, true);
        m_player.setViewAngles(m_player.yaw() + 90.0f * step, -4.0f);
    }

    // Mouse look is applied exactly: pixels times sensitivity, no smoothing lag,
    // so the number the player sets is the number the game uses. addLook keeps
    // the pitch clamped and wraps the yaw, and never touches movement state.
    if (m_pendingLookX != 0.0f || m_pendingLookY != 0.0f) {
        m_player.addLook(m_pendingLookX, m_pendingLookY, m_sensitivity);
        m_pendingLookX = 0.0f;
        m_pendingLookY = 0.0f;
    }

    // Wish direction in world space from the current yaw.
    const float yawRadians = radiansf(m_player.yaw());
    const glm::vec3 forward(std::cos(yawRadians), 0.0f, std::sin(yawRadians));
    const glm::vec3 right(-std::sin(yawRadians), 0.0f, std::cos(yawRadians));

    glm::vec3 wish(0.0f);
    if (input.keyDown(Key::W)) wish += forward;
    if (input.keyDown(Key::S)) wish -= forward;
    if (input.keyDown(Key::D)) wish += right;
    if (input.keyDown(Key::A)) wish -= right;

    m_playerInput.wishDirection = wish;
    m_playerInput.sprint = input.keyDown(Key::LeftShift);
    m_playerInput.jump = input.keyDown(Key::Space);
    m_playerInput.crouch = input.keyDown(Key::LeftControl) || input.keyDown(Key::C);

    if (!m_walkWaypoints.empty()) updateWalkRoute(step);

    m_previousEyePosition = m_player.eyePosition();
    m_previousYawDegrees = m_player.yaw();
    m_previousPitchDegrees = m_player.pitch();

    if (m_playerAlive && m_round.phase() != RoundPhase::Halftime) m_player.update(m_playerInput, step);
    if (m_isServer) updateRemotePlayers(step);

    // --- Combat ---
    if (!kCombatEnabled) {
        m_combat.update(step, m_scene);
        return;
    }
    m_audio.setListener(m_player.eyePosition(), viewForward(m_player.yaw(), m_player.pitch()),
                        glm::vec3(0.0f, 1.0f, 0.0f));
    m_arsenal.update(step);
    if (m_muzzleFlash > 0.0f) m_muzzleFlash = std::max(0.0f, m_muzzleFlash - step);
    m_weaponKick = std::max(0.0f, m_weaponKick - step * 6.0f);

    if (m_smokeThrowEdge) {
        m_smokeThrowEdge = false;
        throwGrenade(GrenadeKind::Smoke);
    }
    if (m_flashThrowEdge) {
        m_flashThrowEdge = false;
        throwGrenade(GrenadeKind::Flash);
    }
    updateGrenades(step);
    updateGroundWeaponHighlight(step);

    const Input& rawInput = m_window.input();
    const bool triggerHeld = rawInput.mouseDown(0) && m_cursorCaptured && m_playerAlive;
    const bool triggerPressed = m_triggerEdge && m_cursorCaptured && m_playerAlive;
    m_triggerEdge = false;

    const glm::vec3 playerVelocity = m_player.velocity();
    const float horizontalSpeed =
        std::sqrt(playerVelocity.x * playerVelocity.x + playerVelocity.z * playerVelocity.z);
    const bool roundLive = m_round.phase() == RoundPhase::Live;
    {
        const std::string& weapon = m_arsenal.current().id;
        if (weapon == "pistol") m_lastWeaponSound = SoundId::PistolShot;
        else if (weapon == "rifle") m_lastWeaponSound = SoundId::RifleShot;
        else if (weapon == "smg") m_lastWeaponSound = SoundId::SmgShot;
        else if (weapon == "shotgun") m_lastWeaponSound = SoundId::ShotgunShot;
        else if (weapon == "sniper") m_lastWeaponSound = SoundId::SniperShot;
        else if (weapon == "machinegun") m_lastWeaponSound = SoundId::MachineGunShot;
        else if (weapon == "knife") m_lastWeaponSound = SoundId::KnifeSwing;
    }
    ShotRequest shot;
    bool dryFire = false;
    if (roundLive && m_arsenal.updateTrigger(triggerHeld, triggerPressed, horizontalSpeed, &shot, &dryFire)) {
        firePlayerShot(shot);

        m_muzzleFlash = m_arsenal.current().id == "knife" ? 0.0f : 0.055f;
        const float shotVolume = 0.80f + 0.11f * Arsenal::nextRandom(&m_randomState);
        const float shotPitch = 0.94f + 0.12f * Arsenal::nextRandom(&m_randomState);
        m_audio.play(m_lastWeaponSound, shotVolume, shotPitch);
        m_weaponKick = std::min(1.0f, m_weaponKick + 0.35f);
        // Recoil kicks the view up; the player brings it back down.
        m_player.setViewAngles(
            m_player.yaw() + (Arsenal::nextRandom(&m_randomState) - 0.5f) * 0.35f,
            m_player.pitch() + shot.recoilDegrees);
    }
    if (dryFire) m_audio.play(SoundId::DryFire, 0.62f);
    if (m_arsenal.magazineAmmo() == 0 && !m_arsenal.reloading()) {
        if (m_arsenal.startReload()) m_audio.play(SoundId::Reload, 0.6f);
    }
    m_combat.update(step, m_scene);

    const auto profAiStart = std::chrono::steady_clock::now();
    if (kCombatEnabled && m_nav.valid() && m_walkWaypoints.empty()) {
        if (m_characterLineup) {
            // The line-up holds each figure in one pose: no AI, no round clock.
            m_lineupTime += step;
            syncBotEntities(step);
        } else {
            if (m_round.phase() == RoundPhase::Live) updateBots(step);
            updateRound(step);
        }
        if (m_botHitTimer > 0.0f) m_botHitTimer -= step;
    }
    m_profAiMs += std::chrono::duration<double, std::milli>(
                      std::chrono::steady_clock::now() - profAiStart)
                      .count();

    // Footsteps and the jump/land pair.
    {
        const bool grounded = m_player.grounded();
        const float speed = std::sqrt(m_player.velocity().x * m_player.velocity().x +
                                      m_player.velocity().z * m_player.velocity().z);
        if (grounded && !m_wasGrounded) m_audio.play(SoundId::Land, 0.4f);
        if (!grounded && m_wasGrounded && m_player.velocity().y > 1.0f) {
            m_audio.play(SoundId::Jump, 0.35f);
        }
        if (grounded && speed > 1.2f) {
            m_footstepTimer -= step;
            if (m_footstepTimer <= 0.0f) {
                m_audio.play(SoundId::Footstep, 0.28f, 0.93f + 0.14f * Arsenal::nextRandom(&m_randomState));
                m_footstepTimer = speed > 6.0f ? 0.30f : 0.44f;
            }
        } else {
            m_footstepTimer = 0.0f;
        }
        m_wasGrounded = grounded;
    }

    // Verification: the capsule must never end a step inside geometry.
    const float penetration = m_world.deepestPenetration(m_player.feetPosition(),
                                                         m_player.capsule());
    m_maxPenetration = std::max(m_maxPenetration, static_cast<double>(penetration));
}

void GameApp::applyCameraInterpolation(double alpha) {
    const float t = static_cast<float>(clampf(static_cast<float>(alpha), 0.0f, 1.0f));
    const glm::vec3 eye = m_previousEyePosition + (m_player.eyePosition() - m_previousEyePosition) * t;
    const float yaw = m_previousYawDegrees + (m_player.yaw() - m_previousYawDegrees) * t;
    const float pitch = m_previousPitchDegrees + (m_player.pitch() - m_previousPitchDegrees) * t;

    m_camera.setPosition(eye);
    m_camera.setAngles(yaw, pitch);
    m_camera.setAspect(m_window.aspect());
    m_camera.setFieldOfView(m_fieldOfView);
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
    const char* subtitle = "TACTICAL DEFUSAL";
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
        subtitle = m_round.playerScore() > m_round.opponentScore() ? "VICTORY" : "DEFEAT";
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
            rowHeightBase = std::max(theme.px(22.0f),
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
        stat("MODE", "DEFUSAL");
        stat("MAP", "YARD");
        stat("SQUADS", "5 V 5");
        stat("ROUNDS", "FIRST TO 7");
        stat("SIDES SWITCH", "AFTER 6");
        innerY += theme.px(10.0f);
        paragraph({"You start on the attack, carrying the bomb.",
                   "G drops it, E plants it. After six rounds",
                   "the sides switch and you defend."});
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
        std::snprintf(buffer, sizeof(buffer), "%d - %d", m_round.playerScore(), m_round.opponentScore());
        stat("FINAL SCORE", buffer);
        stat("OUTCOME", m_round.playerScore() > m_round.opponentScore() ? "YOU WON"
                          : m_round.playerScore() < m_round.opponentScore() ? "YOU LOST"
                                                                            : "DRAW");
        stat("ROUNDS PLAYED", std::to_string(m_round.roundNumber() - 1));
        innerY += theme.px(10.0f);
        paragraph({"Play again starts a fresh match with the",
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

bool GameApp::buyItem(std::size_t index) {
    if (index >= m_buyMenu.itemCount()) return false;
    const BuyItem& chosen = m_buyMenu.item(index);
    if (chosen.isGrenade) {
        const int max = chosen.grenadeKind == GrenadeKind::Smoke ? BuyMenu::kMaxSmoke
                                                                 : BuyMenu::kMaxFlash;
        int& carried = chosen.grenadeKind == GrenadeKind::Smoke ? m_smokeGrenades
                                                                : m_flashGrenades;
        if (carried >= max) {
            SF_INFO("Buy refused: already carrying %d %s", carried,
                    grenadeKindName(chosen.grenadeKind));
            return false;
        }
        if (m_playerMoney < chosen.price) {
            SF_INFO("Buy refused: %s", chosen.label.c_str());
            return false;
        }
        m_playerMoney -= chosen.price;
        ++carried;
        m_audio.play(SoundId::Purchase, 0.6f);
        SF_INFO("Bought %s, %d carried, $%d left", chosen.label.c_str(), carried, m_playerMoney);
        return true;
    }
    if (m_buyMenu.item(index).isArmour && m_playerArmour > 0.0f) {
        // Already wearing kevlar: buying it again would take his money for
        // nothing, and the card already says WORN.
        SF_INFO("Buy refused: kevlar is already on");
        return false;
    }
    const std::string bought = m_buyMenu.purchase(index, &m_playerMoney);
    if (bought.empty()) {
        SF_INFO("Buy refused: %s", m_buyMenu.item(index).label.c_str());
        return false;
    }
    if (bought == "armour") {
        m_playerArmour = 100.0f;
    } else {
        m_arsenal.refillWeapon(bought);
        m_arsenal.equipById(bought);
    }
    m_audio.play(SoundId::Purchase, 0.6f);
    SF_INFO("Bought %s, $%d left", bought.c_str(), m_playerMoney);
    return true;
}

void GameApp::throwGrenade(GrenadeKind kind) {
    if (!m_playerAlive || m_round.phase() != RoundPhase::Live) return;
    int& carried = kind == GrenadeKind::Smoke ? m_smokeGrenades : m_flashGrenades;
    if (carried <= 0) {
        SF_INFO("No %s carried", grenadeKindName(kind));
        return;
    }
    const glm::vec3 forward = viewForward(m_player.yaw(), m_player.pitch());
    const glm::vec3 origin = m_player.eyePosition() + forward * 0.45f;
    // A throw leaves the hand with a little lift so it arcs instead of firing
    // flat at the crosshair.
    const glm::vec3 direction = forward + glm::vec3(0.0f, 0.10f, 0.0f);
    if (!m_grenades.throwGrenade(kind, origin, direction, playerRole(), true)) return;
    --carried;
    m_audio.play(SoundId::KnifeSwing, 0.5f);
    SF_INFO("%s thrown, %d left", grenadeKindName(kind), carried);
}

void GameApp::dropWeapon(const std::string& id, const glm::vec3& position, int magazine) {
    const HeldWeapon* held = heldWeaponFor(id);
    if (held == nullptr || held->bodyMesh == 0) return;
    const EntityId entity = m_scene.createEntity("ground-" + id);
    Entity& weapon = m_scene.entity(entity);
    // Rest pose: down on its side and laid across the lane at an angle, the way
    // a rifle is dropped. Across the view the whole length of it is on screen;
    // along the view it foreshortens to a stick, and stood upright it is a
    // vertical line. True scale, the same mesh the man is carrying.
    const float acrossLane = -m_player.yaw() + 28.0f;
    weapon.transform.position = position + glm::vec3(0.0f, 0.09f, 0.0f);
    weapon.transform.scale = glm::vec3(1.0f);
    weapon.transform.rotationDegrees = glm::vec3(0.0f, acrossLane, 90.0f);
    weapon.worldBoundsCenter = weapon.transform.position;
    weapon.worldBoundsRadius = 0.6f;
    // Its own copy of the material, so the highlight on the one he can reach
    // does not light up every gun in the level.
    const uint32_t source = held->material != 0 ? held->material : m_arenaHandles.weaponMaterial;
    Material dropped = m_scene.material(source);
    // A gun lying in the shade of a wall came out black: the albedo is dark
    // metal and in shadow there is nothing to catch. The dropped weapon takes a
    // plain mid tone with a faint self lit floor, which is what makes it read as
    // a gun on the pavement instead of a smudge. One material on one small
    // object, no extra pass.
    dropped.albedoTexture = 0;
    dropped.tint = glm::vec3(0.95f, 0.89f, 0.74f);
    dropped.roughness = 0.42f;
    const glm::vec3 baseEmissive(0.34f, 0.30f, 0.22f);
    dropped.emissive = baseEmissive;
    const uint32_t dropMaterial = m_scene.addMaterial(dropped);
    m_scene.setMesh(entity, held->bodyMesh, dropMaterial, true);
    m_groundWeapons.push_back({id, weapon.transform.position, magazine, entity, dropMaterial,
                               baseEmissive});
    SF_INFO("Weapon on the ground: %s at %.1f %.1f %.1f", id.c_str(), position.x, position.y,
            position.z);
}

const GameApp::GroundWeapon* GameApp::weaponInReach() const {
    if (!m_playerAlive) return nullptr;
    const glm::vec3 eye = m_player.eyePosition();
    const glm::vec3 forward = viewForward(m_player.yaw(), m_player.pitch());
    const GroundWeapon* best = nullptr;
    // Measured from the eye, so this is roughly arm's length plus a step: he
    // should not have to stand on it for the prompt to appear.
    float bestDistance = 3.2f;
    for (const GroundWeapon& weapon : m_groundWeapons) {
        const glm::vec3 toWeapon = weapon.position - eye;
        const float distance = glm::length(toWeapon);
        if (distance > bestDistance) continue;
        if (distance > 1e-3f && glm::dot(toWeapon / distance, forward) < 0.35f) continue;
        best = &weapon;
        bestDistance = distance;
    }
    return best;
}

bool GameApp::pickUpWeapon() {
    const GroundWeapon* weapon = weaponInReach();
    if (weapon == nullptr) return false;
    const std::string id = weapon->id;
    const EntityId entityId = weapon->entity;
    const int groundMagazine = weapon->magazine;
    // What is in his hands goes down where he is standing, carrying its own
    // magazine. Taking a gun off the floor is a swap, not a second gun.
    const std::string previousId = m_arsenal.current().id;
    const int previousMagazine = m_arsenal.magazineAmmo();
    // Park the entity out of the world: the scene has no removal, and a weapon
    // under the level is invisible and costs nothing.
    Entity& entity = m_scene.entity(entityId);
    entity.transform.position = glm::vec3(0.0f, -200.0f, 0.0f);
    entity.worldBoundsCenter = entity.transform.position;
    m_groundWeapons.erase(
        std::remove_if(m_groundWeapons.begin(), m_groundWeapons.end(),
                       [entityId](const GroundWeapon& candidate) {
                           return candidate.entity == entityId;
                       }),
        m_groundWeapons.end());
    // He gets the rounds the gun was carrying, not a fresh magazine out of
    // nowhere. A weapon he already owned keeps the reserve he had for it.
    const bool owned = m_arsenal.hasWeapon(id);
    if (owned) {
        m_arsenal.setMagazine(id, groundMagazine);
    } else {
        m_arsenal.refillWeapon(id);
        m_arsenal.setMagazine(id, groundMagazine);
    }
    m_arsenal.equipById(id);
    if (!previousId.empty() && previousId != id) {
        dropWeapon(previousId, m_nav.nearestWalkable(m_player.feetPosition()), previousMagazine);
    }
    m_audio.play(SoundId::Reload, 0.5f);
    SF_INFO("Picked up %s (%d in the magazine), %s put down", id.c_str(), groundMagazine,
            previousId.c_str());
    return true;
}

void GameApp::updateGroundWeaponHighlight(float stepSeconds) {
    m_pickupPulse += stepSeconds;
    const GroundWeapon* reachable = weaponInReach();
    // A slow warm pulse, about a beat and a half a second, so the eye catches it
    // while he is moving past. Everything out of reach stays exactly as it was.
    const float wave = 0.5f + 0.5f * std::sin(m_pickupPulse * 4.4f);
    const glm::vec3 glow(0.46f, 0.36f, 0.16f);
    for (const GroundWeapon& weapon : m_groundWeapons) {
        if (weapon.material == 0) continue;
        Material& material = m_scene.materialForEdit(weapon.material);
        const bool lit = reachable != nullptr && reachable->entity == weapon.entity;
        material.emissive = lit ? weapon.baseEmissive + glow * (0.45f + 0.55f * wave)
                                : weapon.baseEmissive;
    }
}

void GameApp::clearGroundWeapons() {
    for (const GroundWeapon& weapon : m_groundWeapons) {
        if (weapon.entity == kInvalidEntity) continue;
        Entity& entity = m_scene.entity(weapon.entity);
        entity.transform.position = glm::vec3(0.0f, -200.0f, 0.0f);
        entity.worldBoundsCenter = entity.transform.position;
    }
    m_groundWeapons.clear();
}

void GameApp::updateGrenades(float stepSeconds) {
    m_grenades.update(stepSeconds, m_world);

    // A flash that went off this step blinds whoever was looking at it. The
    // player and the bots go through the same rule, so a bot is never blinded by
    // a burst the player could not see.
    for (const FlashBurst& burst : m_grenades.bursts()) {
        m_flashVisuals.push_back({burst.position, 0.0f});
        m_audio.playAt(SoundId::FlashBang, burst.position, 0.95f);
        const glm::vec3 forward = viewForward(m_player.yaw(), m_player.pitch());
        const float seconds = GrenadeSystem::flashSeconds(burst, m_player.eyePosition(), forward,
                                                          m_world);
        if (seconds > m_flashBlind) {
            m_flashBlind = seconds;
            m_flashPeak = std::max(m_flashPeak, seconds);
        }
        for (Bot& bot : m_bots) {
            if (!bot.alive()) continue;
            const float botSeconds = GrenadeSystem::flashSeconds(burst, bot.eyePosition(),
                                                                 bot.forward(), m_world);
            if (botSeconds > 0.0f) {
                bot.applyFlash(botSeconds);
                SF_INFO("Flash blinded bot team=%d burst_team=%d for %.2fs", bot.team(),
                        burst.team, botSeconds);
            }
        }
    }
    m_grenades.clearBursts();

    // A smoke canister landing starts venting: the sound plays where it pops.
    const std::size_t cloudsBefore = m_grenades.clouds().size();
    if (cloudsBefore > m_cloudsSeen) {
        m_audio.playAt(SoundId::SmokePop, m_grenades.clouds().back().center, 0.8f);
        SF_INFO("Smoke cloud up at %.1f %.1f %.1f", m_grenades.clouds().back().center.x,
                m_grenades.clouds().back().center.y, m_grenades.clouds().back().center.z);
    }
    m_cloudsSeen = cloudsBefore;

    if (m_flashBlind > 0.0f) m_flashBlind = std::max(0.0f, m_flashBlind - stepSeconds);
    if (m_flashBlind <= 0.0f) m_flashPeak = 0.0f;
    for (FlashVisual& visual : m_flashVisuals) visual.age += stepSeconds;
    m_flashVisuals.erase(std::remove_if(m_flashVisuals.begin(), m_flashVisuals.end(),
                                        [](const FlashVisual& visual) { return visual.age > 0.35f; }),
                         m_flashVisuals.end());
}

void GameApp::drawSmoke() {
    m_smoke.beginFrame();
    // Each cloud is a stack of puffs on a fixed spiral, so it reads as a volume
    // with a lit side and a soft edge instead of one flat card.
    // Particle quality scales how many puffs a cloud is built from. The puff count
    // is the whole cost of a smoke cloud, so this is the knob that matters on a
    // card with no fill rate to spare.
    const int kPuffsPerCloud = m_graphics.particleQuality == 0   ? 14
                              : m_graphics.particleQuality == 1 ? 40
                                                                : 64;
    // A cheap deterministic hash, so a cloud's shape is irregular but the same
    // every time it is drawn.
    const auto hash01 = [](int index, int salt) {
        unsigned int h = static_cast<unsigned int>(index) * 2654435761u ^
                         (static_cast<unsigned int>(salt) * 40503u);
        h ^= h >> 15;
        h *= 2246822519u;
        h ^= h >> 13;
        return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0xFFFFFF);
    };
    for (const SmokeCloud& cloud : m_grenades.clouds()) {
        const float radius = cloud.currentRadius();
        if (radius <= 0.05f) continue;
        const float fullness = cloud.fullness();
        for (int index = 0; index < kPuffsPerCloud; ++index) {
            const float t = (static_cast<float>(index) + 0.5f) / static_cast<float>(kPuffsPerCloud);
            const float height = 1.0f - 2.0f * t;
            const float ring = std::sqrt(std::max(0.0f, 1.0f - height * height));
            const float angle = static_cast<float>(index) * 2.39996f;
            const glm::vec3 direction(std::cos(angle) * ring, height, std::sin(angle) * ring);
            // Filled through the volume, not laid on its surface: a line of sight
            // then crosses a dozen puffs instead of two, which is what makes the
            // middle of the cloud actually hide what is behind it.
            const float spread = std::cbrt(t) * 0.85f;
            const glm::vec3 jitter((hash01(index, 1) - 0.5f) * 0.30f,
                                   (hash01(index, 2) - 0.5f) * 0.26f,
                                   (hash01(index, 3) - 0.5f) * 0.30f);
            const glm::vec3 center = cloud.center + (direction * spread + jitter) * radius;
            const float size = radius * (0.60f + 0.22f * hash01(index, 4));
            // Puffs low in the cloud are a shade darker, which is what gives the
            // volume a top and a bottom instead of reading as one flat sheet.
            const float shade = 0.58f + 0.26f * (0.5f + 0.5f * height);
            const float alpha = 0.50f * fullness;
            m_smoke.addPuff(center, size, glm::vec4(shade, shade + 0.01f, shade + 0.04f, alpha));
        }
        // Billows over the top, so the cloud's outline is lumpy rather than the
        // flat lid a sphere of puffs gives on its own.
        const int billows =
            m_graphics.particleQuality == 0 ? 4 : m_graphics.particleQuality == 1 ? 10 : 16;
        for (int billow = 0; billow < billows; ++billow) {
            const float angle = static_cast<float>(billow) * 2.39996f;
            const float height = 0.35f + 0.75f * hash01(billow, 7);
            const float ring = std::sqrt(std::max(0.0f, 1.0f - height * height));
            const glm::vec3 offset(std::cos(angle) * ring * 0.85f, height,
                                   std::sin(angle) * ring * 0.85f);
            const float size = radius * (0.70f + 0.30f * hash01(billow, 8));
            const float shade = 0.72f + 0.14f * hash01(billow, 9);
            m_smoke.addPuff(cloud.center + offset * radius, size,
                            glm::vec4(shade, shade + 0.01f, shade + 0.04f, 0.42f * fullness));
        }
        // A dense core so the middle of the cloud is properly blind.
        for (int core = 0; core < 6; ++core) {
            const float angle = static_cast<float>(core) * 1.7f;
            const glm::vec3 offset(std::cos(angle) * radius * 0.22f,
                                   0.10f * radius * static_cast<float>(core - 2),
                                   std::sin(angle) * radius * 0.22f);
            m_smoke.addPuff(cloud.center + offset, radius * 1.25f,
                            glm::vec4(0.70f, 0.71f, 0.75f, 0.44f * fullness));
        }
        // A wider, flatter skirt where the canister vented, so the cloud meets
        // the ground instead of floating.
        m_smoke.addPuff(cloud.center + glm::vec3(0.0f, 0.15f, 0.0f), radius * 1.45f,
                        glm::vec4(0.60f, 0.61f, 0.65f, 0.16f * fullness));
    }

    for (const FlashVisual& visual : m_flashVisuals) {
        const float t = std::clamp(visual.age / 0.35f, 0.0f, 1.0f);
        const float alpha = (1.0f - t) * 0.95f;
        const float size = 1.2f + 3.4f * t;
        m_smoke.addPuff(visual.position, size, glm::vec4(1.0f, 0.97f, 0.88f, alpha));
        m_smoke.addPuff(visual.position, size * 1.6f, glm::vec4(1.0f, 0.92f, 0.75f, alpha * 0.45f));
    }
    m_smoke.render(m_camera);
}

void GameApp::drawBuyMenu() {
    const int width = m_renderer.viewportWidth();
    const int height = m_renderer.viewportHeight();
    if (width <= 0 || height <= 0) return;

    const UiTheme theme = UiTheme::fromHeight(height);
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);
    const std::size_t count = m_buyMenu.itemCount();
    if (count == 0) return;

    const int columns = 4;
    const int rows = static_cast<int>((count + columns - 1) / columns);
    const float bandHeight = theme.px(38.0f);
    const float cardGap = theme.px(10.0f);
    const float panelWidth = std::min(theme.px(900.0f), w - theme.px(64.0f));
    const float innerWidth = panelWidth - theme.px(36.0f);
    const float cardWidth = (innerWidth - cardGap * static_cast<float>(columns - 1)) /
                            static_cast<float>(columns);
    const float cardHeight = theme.px(96.0f);
    const float footerHeight = theme.px(46.0f);
    const float panelHeight = bandHeight + theme.px(16.0f) +
                              static_cast<float>(rows) * cardHeight +
                              static_cast<float>(rows - 1) * cardGap + footerHeight;
    const float x = (w - panelWidth) * 0.5f;
    const float y = (h - panelHeight) * 0.5f - theme.px(16.0f);

    uiPanel(m_overlay, theme, x, y, panelWidth, panelHeight, bandHeight);

    uiText(m_overlay, theme, x + theme.px(18.0f), y + theme.px(9.0f), theme.accent, "BUY", 0.86f);
    const float clock = std::max(0.0f, m_round.timeRemaining());
    char buffer[96];
    std::snprintf(buffer, sizeof(buffer), "BUY PHASE CLOSES IN %d:%02d", static_cast<int>(clock) / 60,
                  static_cast<int>(clock) % 60);
    uiText(m_overlay, theme, x + theme.px(80.0f), y + theme.px(11.0f), theme.textDim, buffer, 0.66f);

    std::snprintf(buffer, sizeof(buffer), "WALLET  $%d", m_playerMoney);
    const float walletWidth = m_overlay.measureTextWidth(buffer, theme.px(0.75f));
    uiText(m_overlay, theme, x + panelWidth - walletWidth - theme.px(18.0f), y + theme.px(11.0f),
           theme.good, buffer, 0.75f);

    m_buyHits.clear();
    const float gridTop = y + bandHeight + theme.px(16.0f);
    for (std::size_t i = 0; i < count; ++i) {
        const BuyItem& item = m_buyMenu.item(i);
        const int column = static_cast<int>(i) % columns;
        const int row = static_cast<int>(i) / columns;
        // A short last row centres under the full rows instead of hanging left.
        const int lastRowCount = static_cast<int>(count) % columns;
        const int itemsInRow = (row == rows - 1 && lastRowCount != 0) ? lastRowCount : columns;
        const float rowInset = static_cast<float>(columns - itemsInRow) * (cardWidth + cardGap) * 0.5f;
        const float cardX = x + theme.px(18.0f) + rowInset +
                            static_cast<float>(column) * (cardWidth + cardGap);
        const float cardY = gridTop + static_cast<float>(row) * (cardHeight + cardGap);
        m_buyHits.push_back({cardX, cardY, cardWidth, cardHeight, static_cast<int>(i)});

        const bool selected = static_cast<int>(i) == m_buyIndex;
        const bool affordable = m_playerMoney >= item.price;
        // Already his: the equipped weapon, or kevlar he is wearing. Neither
        // row may talk about money, and buying it again must not spend any.
        int carriedGrenades = 0;
        int maxGrenades = 0;
        if (item.isGrenade) {
            carriedGrenades = item.grenadeKind == GrenadeKind::Smoke ? m_smokeGrenades
                                                                     : m_flashGrenades;
            maxGrenades = item.grenadeKind == GrenadeKind::Smoke ? BuyMenu::kMaxSmoke
                                                                 : BuyMenu::kMaxFlash;
        }
        const bool owned = item.isGrenade
                               ? carriedGrenades >= maxGrenades
                               : (item.isArmour ? m_playerArmour > 0.0f
                                                : item.id == m_arsenal.current().id);

        m_overlay.drawRect(cardX, cardY, cardWidth, cardHeight,
                           selected ? glm::vec4(0.10f, 0.12f, 0.15f, 0.98f) : theme.panelDeep);
        m_overlay.drawBorder(cardX, cardY, cardWidth, cardHeight, theme.px(1.0f),
                             selected ? theme.accent
                                      : glm::vec4(theme.border.r, theme.border.g, theme.border.b,
                                                  affordable ? 0.95f : 0.45f));
        if (selected) {
            m_overlay.drawRect(cardX, cardY, cardWidth, theme.px(3.0f), theme.accent);
        }

        char slot[8];
        std::snprintf(slot, sizeof(slot), "%zu", i + 1);
        uiChip(m_overlay, theme, cardX + theme.px(10.0f), cardY + theme.px(10.0f), slot,
               selected ? theme.accent : theme.textDim, true);

        std::string name = item.label;
        for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const glm::vec4 nameColour = affordable ? theme.text : theme.textFaint;
        m_overlay.drawTextShadowed(cardX + theme.px(10.0f), cardY + theme.px(44.0f), nameColour,
                                   name, theme.px(0.75f));

        // An owned row never talks about money: red already means "cannot afford",
        // so a price next to IN HAND would say the opposite of what it means.
        if (!owned) {
            std::snprintf(buffer, sizeof(buffer), "$%d", item.price);
            m_overlay.drawTextShadowed(cardX + theme.px(10.0f), cardY + theme.px(68.0f),
                                       affordable ? theme.good : theme.bad, buffer,
                                       theme.px(0.75f));
        }

        // The state sits on the price row, where the eye already is.
        std::string state;
        glm::vec4 stateColour = theme.textFaint;
        if (item.isGrenade) {
            char carried[16];
            std::snprintf(carried, sizeof(carried), "%d / %d", carriedGrenades, maxGrenades);
            state = owned ? "FULL" : carried;
            stateColour = owned ? theme.good : theme.textDim;
        } else if (owned) {
            state = item.isArmour ? "WORN" : "IN HAND";
            stateColour = theme.good;
        } else if (!affordable) {
            char need[32];
            std::snprintf(need, sizeof(need), "NEED $%d", item.price - m_playerMoney);
            state = need;
            stateColour = theme.bad;
        } else {
            state = item.isArmour ? "ARMOUR" : "WEAPON";
        }
        const float stateWidth = m_overlay.measureTextWidth(state, theme.px(0.75f));
        m_overlay.drawTextShadowed(cardX + cardWidth - stateWidth - theme.px(12.0f),
                                   cardY + theme.px(70.0f), stateColour, state, theme.px(0.75f));
    }

    const float footerY = y + panelHeight - footerHeight + theme.px(6.0f);
    m_overlay.drawRect(x + theme.px(1.0f), footerY - theme.px(4.0f), panelWidth - theme.px(2.0f),
                       theme.px(1.0f), theme.border);
    if (m_buyIndex >= 0 && static_cast<std::size_t>(m_buyIndex) < count) {
        const BuyItem& item = m_buyMenu.item(m_buyIndex);
        std::string name = item.label;
        for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        int carriedGrenades = 0;
        int maxGrenades = 0;
        if (item.isGrenade) {
            carriedGrenades = item.grenadeKind == GrenadeKind::Smoke ? m_smokeGrenades
                                                                     : m_flashGrenades;
            maxGrenades = item.grenadeKind == GrenadeKind::Smoke ? BuyMenu::kMaxSmoke
                                                                 : BuyMenu::kMaxFlash;
        }
        const bool full = item.isGrenade && carriedGrenades >= maxGrenades;
        const bool owned = item.isGrenade
                               ? full
                               : (item.isArmour ? m_playerArmour > 0.0f
                                                : item.id == m_arsenal.current().id);
        std::snprintf(buffer, sizeof(buffer), "%s   %s", name.c_str(),
                      item.isGrenade
                          ? (full ? "FULL"
                                  : (m_playerMoney >= item.price ? "ENTER OR CLICK TO BUY"
                                                                 : "NOT ENOUGH MONEY"))
                          : (owned ? "ALREADY EQUIPPED"
                                   : (m_playerMoney >= item.price ? "ENTER OR CLICK TO BUY"
                                                                  : "NOT ENOUGH MONEY")));
        uiText(m_overlay, theme, x + theme.px(18.0f), footerY + theme.px(6.0f),
               owned ? theme.good : (m_playerMoney >= item.price ? theme.text : theme.textDim),
               buffer, 0.70f);
    }
    const char* hint = "1-9 BUY    B CLOSE";
    const float hintWidth = m_overlay.measureTextWidth(hint, theme.px(0.75f));
    uiText(m_overlay, theme, x + panelWidth - hintWidth - theme.px(18.0f), footerY + theme.px(8.0f),
           theme.textFaint, hint, 0.60f);
}

void GameApp::buildOverlay() {
    m_overlay.beginFrame();
    const int width = m_renderer.viewportWidth();
    const int height = m_renderer.viewportHeight();
    if (width <= 0 || height <= 0) return;

    if (!m_walkWaypoints.empty()) {
        if (m_walkRouteName == "tour") {
            m_overlay.drawRect(14, 14, 185, 29, glm::vec4(0.04f, 0.06f, 0.08f, 0.88f));
            m_overlay.drawTextShadowed(24, 19, glm::vec4(0.97f, 0.95f, 0.86f, 1.0f), m_tourArea, 0.9f);
        }
        return;
    }
    if (menuIsOpen()) {
        drawMenu();
        return;   // drawFrame renders the batch
    }

    const float centerX = static_cast<float>(width) * 0.5f;
    const float centerY = static_cast<float>(height) * 0.5f;
    const glm::vec4 crosshairColor(0.90f, 0.95f, 0.98f, 0.85f);
    // The gap grows with the weapon's cone so the crosshair reads the spread.
    const glm::vec3 playerVelocity = m_player.velocity();
    const float speed = std::sqrt(playerVelocity.x * playerVelocity.x +
                                  playerVelocity.z * playerVelocity.z);
    const float speedFraction = std::clamp(speed / 7.6f, 0.0f, 1.0f);
    const float cone = kCombatEnabled ? m_arsenal.current().spreadDegrees +
                                            m_arsenal.current().moveSpreadDegrees * speedFraction
                                      : 0.0f;
    const float gap = 4.0f + cone * 2.4f;
    const float arm = 6.0f;
    m_overlay.drawRect(centerX - gap - arm, centerY - 0.5f, arm, 1.0f, crosshairColor);
    m_overlay.drawRect(centerX + gap, centerY - 0.5f, arm, 1.0f, crosshairColor);
    m_overlay.drawRect(centerX - 0.5f, centerY - gap - arm, 1.0f, arm, crosshairColor);
    m_overlay.drawRect(centerX - 0.5f, centerY + gap, 1.0f, arm, crosshairColor);

    // Hit marker.
    if (kCombatEnabled && m_combat.hitMarkerTimer() > 0.0f) {
        const glm::vec4 marker = m_combat.lastHitWasHeadshot() ? glm::vec4(1.0f, 0.35f, 0.25f, 0.95f)
                                                               : glm::vec4(1.0f, 0.95f, 0.85f, 0.9f);
        const float inner = 5.0f;
        const float outer = 12.0f;
        m_overlay.drawRect(centerX + inner, centerY + inner, outer - inner, 1.5f, marker);
        m_overlay.drawRect(centerX + inner, centerY + inner, 1.5f, outer - inner, marker);
        m_overlay.drawRect(centerX - outer, centerY + inner, outer - inner, 1.5f, marker);
        m_overlay.drawRect(centerX - outer, centerY + inner, 1.5f, outer - inner, marker);
        m_overlay.drawRect(centerX + inner, centerY - outer, outer - inner, 1.5f, marker);
        m_overlay.drawRect(centerX + outer - 1.5f, centerY - outer, 1.5f, outer - inner, marker);
        m_overlay.drawRect(centerX - outer, centerY - outer, outer - inner, 1.5f, marker);
        m_overlay.drawRect(centerX - outer, centerY - outer, 1.5f, outer - inner, marker);
    }

    // Round banner: phase, clock, score and bomb state, always visible.
    {
        char banner[160];
        const float phaseTimer = m_round.timeRemaining();
        if (m_round.phase() == RoundPhase::Live && m_round.bomb() == BombState::Planted) {
            std::snprintf(banner, sizeof(banner), "%s  bomb %.0f s", "BOMB PLANTED",
                          m_round.bombTimeRemaining());
        } else {
            const int minutes = static_cast<int>(phaseTimer) / 60;
            const int seconds = static_cast<int>(phaseTimer) % 60;
            std::snprintf(banner, sizeof(banner), "%s  %d:%02d", roundPhaseName(m_round.phase()),
                          minutes, seconds);
        }
        const float bannerScale = 1.0f;
        const float bannerWidth = m_overlay.measureTextWidth(banner, bannerScale);
        m_overlay.drawTextShadowed(centerX - bannerWidth * 0.5f, 10.0f,
                                   glm::vec4(1.0f, 0.92f, 0.72f, 1.0f), banner, bannerScale);

        char score[64];
        std::snprintf(score, sizeof(score), "%d  -  %d", m_round.playerScore(),
                      m_round.opponentScore());
        const float scoreScale = 1.4f;
        const float scoreWidth = m_overlay.measureTextWidth(score, scoreScale);
        m_overlay.drawTextShadowed(centerX - scoreWidth * 0.5f, 34.0f,
                                   glm::vec4(0.95f, 0.97f, 1.0f, 1.0f), score, scoreScale);

        // Top right, clear of the score, the timer and the debug overlay.
        const char* role = playerRole() == RoundManager::kAttackingTeam ?
            (m_bombCarrier == -1 ? "ATTACKERS | CARRYING THE BOMB" : "ATTACKERS")
            : "DEFENDERS";
        const float roleScale = 0.72f;
        const float roleWidth = m_overlay.measureTextWidth(role, roleScale);
        m_overlay.drawTextShadowed(static_cast<float>(width) - roleWidth - 12.0f, 10.0f,
                                   glm::vec4(0.80f, 0.86f, 0.92f, 1.0f), role, roleScale);
        // Plant and defuse prompts, with the progress bar for the hold.
        const bool holdingUse = m_window.input().keyDown(Key::E);
        const char* prompt = nullptr;
        float progress = 0.0f;
        if (m_round.phase() == RoundPhase::Live) {
            if (m_bombCarrier == -1 && m_round.bomb() == BombState::Carried && playerAtBombSite()) {
                prompt = holdingUse ? "PLANTING THE BOMB" : "HOLD  E  TO PLANT THE BOMB";
                progress = m_round.plantProgress();
            } else if (m_round.bomb() == BombState::Dropped && canUseBomb()) {
                prompt = "E  PICK UP THE BOMB";
            } else if (m_round.bomb() == BombState::Planted && canUseBomb()) {
                prompt = holdingUse ? "DEFUSING" : "HOLD  E  TO DEFUSE";
                progress = m_round.defuseProgress();
            }
        }
        if (prompt) {
            const float promptScale = 0.9f;
            const float promptWidth = m_overlay.measureTextWidth(prompt, promptScale);
            m_overlay.drawTextShadowed(centerX - promptWidth * 0.5f, centerY + 70.0f,
                                       glm::vec4(1.0f, 0.85f, 0.45f, 1.0f), prompt, promptScale);
            if (progress > 0.0f) {
                const float barWidth = 220.0f;
                m_overlay.drawRect(centerX - barWidth * 0.5f, centerY + 96.0f, barWidth, 8.0f,
                                   glm::vec4(0.12f, 0.13f, 0.15f, 0.9f));
                m_overlay.drawRect(centerX - barWidth * 0.5f, centerY + 96.0f, barWidth * progress,
                                   8.0f, glm::vec4(1.0f, 0.72f, 0.30f, 0.95f));
            }
        }
    }

    // Wallet, armour and the buy menu itself.
    {
        char wallet[96];
        std::snprintf(wallet, sizeof(wallet), "$%d%s", m_playerMoney,
                      m_playerArmour > 0.0f ? "   kevlar" : "");
        m_overlay.drawTextShadowed(20.0f, static_cast<float>(height) - 150.0f,
                                   glm::vec4(0.65f, 0.95f, 0.72f, 1.0f), wallet, 0.85f);
        if (m_round.phase() == RoundPhase::Buy && !m_buyMenuOpen) {
            m_overlay.drawTextShadowed(20.0f, static_cast<float>(height) - 126.0f,
                                       glm::vec4(0.75f, 0.80f, 0.86f, 1.0f),
                                       "press  B  to buy", 0.72f);
        }
    }
    if (m_buyMenuOpen) drawBuyMenu();

    // What is on the floor at his feet: named, with the key that takes it.
    if (!m_buyMenuOpen && m_screen == Screen::Playing) {
        const GroundWeapon* reachable = weaponInReach();
        if (reachable != nullptr) {
            std::string name = reachable->id;
            for (const WeaponDefinition& definition : m_weaponDatabase.all()) {
                if (definition.id == reachable->id) name = definition.displayName;
            }
            for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            char prompt[96];
            std::snprintf(prompt, sizeof(prompt), "E   PICK UP   %s", name.c_str());
            const float promptWidth = m_overlay.measureTextWidth(prompt, 0.78f);
            const float promptY = static_cast<float>(height) * 0.5f + 34.0f;
            m_overlay.drawTextShadowed((static_cast<float>(width) - promptWidth) * 0.5f, promptY,
                                       glm::vec4(1.0f, 0.94f, 0.78f, 1.0f), prompt, 0.78f);
        }
    }

    // The real HUD, always on: ammo, kill feed and health.
    {
        char ammo[64];
        std::snprintf(ammo, sizeof(ammo), "%d", m_arsenal.magazineAmmo());
        const float ammoScale = 1.5f;
        const float ammoWidth = m_overlay.measureTextWidth(ammo, ammoScale);
        m_overlay.drawTextShadowed(static_cast<float>(width) - ammoWidth - 24.0f,
                                   static_cast<float>(height) - 96.0f,
                                   glm::vec4(1.0f, 0.95f, 0.88f, 1.0f), ammo, ammoScale);
        char reserve[64];
        std::snprintf(reserve, sizeof(reserve), "/ %d", m_arsenal.reserveAmmo());
        m_overlay.drawTextShadowed(static_cast<float>(width) - ammoWidth - 20.0f,
                                   static_cast<float>(height) - 62.0f,
                                   glm::vec4(0.78f, 0.80f, 0.84f, 1.0f), reserve, 0.62f);
        // What is left in the kit, on the same side as the ammo so the eye finds
        // it without hunting.
        char grenades[64];
        std::snprintf(grenades, sizeof(grenades), "SMOKE %d    FLASH %d", m_smokeGrenades,
                      m_flashGrenades);
        const float grenadeWidth = m_overlay.measureTextWidth(grenades, 0.62f);
        m_overlay.drawTextShadowed(static_cast<float>(width) - grenadeWidth - 24.0f,
                                   static_cast<float>(height) - 126.0f,
                                   m_smokeGrenades > 0 || m_flashGrenades > 0
                                       ? glm::vec4(0.80f, 0.84f, 0.88f, 1.0f)
                                       : glm::vec4(0.62f, 0.66f, 0.70f, 1.0f),
                                   grenades, 0.62f);
        if (m_arsenal.reloading()) {
            const float barWidth = 120.0f;
            m_overlay.drawRect(static_cast<float>(width) - barWidth - 24.0f,
                               static_cast<float>(height) - 42.0f, barWidth, 6.0f,
                               glm::vec4(0.12f, 0.13f, 0.15f, 0.9f));
            m_overlay.drawRect(static_cast<float>(width) - barWidth - 24.0f,
                               static_cast<float>(height) - 42.0f,
                               barWidth * m_arsenal.reloadProgress(), 6.0f,
                               glm::vec4(1.0f, 0.72f, 0.30f, 0.95f));
        }
    }
    {
        // Kill feed, top right, under the role line.
        float feedY = 32.0f;
        const std::vector<std::string>& feed = m_combat.killFeed();
        for (auto it = feed.rbegin(); it != feed.rend(); ++it) {
            const float textWidth = m_overlay.measureTextWidth(*it, 0.62f);
            m_overlay.drawTextShadowed(static_cast<float>(width) - textWidth - 16.0f, feedY,
                                       glm::vec4(1.0f, 0.72f, 0.45f, 1.0f), *it, 0.62f);
            feedY += 18.0f;
        }
    }
    {
        // Health, above the wallet on the left edge.
        char health[64];
        std::snprintf(health, sizeof(health), "HP %.0f", m_playerHealth);
        const glm::vec4 healthColour = m_playerAlive ? glm::vec4(0.92f, 0.96f, 1.0f, 1.0f)
                                                     : glm::vec4(1.0f, 0.45f, 0.40f, 1.0f);
        m_overlay.drawTextShadowed(20.0f, static_cast<float>(height) - 84.0f, healthColour,
                                   m_playerAlive ? health : "DOWN", 0.92f);
        const float barWidth = 130.0f;
        const float barY = static_cast<float>(height) - 62.0f;
        m_overlay.drawRect(20.0f, barY, barWidth, 8.0f, glm::vec4(0.10f, 0.11f, 0.13f, 0.85f));
        m_overlay.drawRect(20.0f, barY, barWidth * std::clamp(m_playerHealth / 100.0f, 0.0f, 1.0f),
                           8.0f, glm::vec4(0.42f, 0.86f, 0.50f, 0.95f));
        if (m_playerArmour > 0.0f) {
            m_overlay.drawRect(20.0f, barY - 6.0f,
                               barWidth * std::clamp(m_playerArmour / 100.0f, 0.0f, 1.0f), 4.0f,
                               glm::vec4(0.45f, 0.68f, 1.0f, 0.95f));
        }
    }

    if (m_flashBlind > 0.0f && m_flashPeak > 0.0f) {
        // A flash whites the view out hard and then lets it back slowly, which
        // is what makes it a blind and not a tint.
        const float strength = std::clamp(m_flashBlind / m_flashPeak, 0.0f, 1.0f);
        // At the peak the view is white, not tinted: a flash you can still read
        // the enemy through is a squint, not a blind. The world only ghosts back
        // in once the burn has dropped below three quarters.
        const float wash = strength > 0.75f ? 1.0f : (strength / 0.75f) * (strength / 0.75f);
        // Effects quality LOW drops the full-screen wash: a blind still works
        // through the bots' own sight and the sound, and a full-screen overlay is
        // the most expensive thing the HUD does on a card with no fill rate.
        if (m_graphics.effectsQuality > 0) {
            m_overlay.drawRect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height),
                               glm::vec4(1.0f, 0.99f, 0.96f, wash));
        }
    }

    // The split is published after everything that draws has drawn, so the
    // numbers the overlay prints belong to the frame it is printed on.
    m_stats.setDrawBreakdown(m_stats.worldDraws(), m_stats.characterDraws(), m_viewModelDraws,
                             m_smokeDrawsThisFrame);

    if (!m_showDebugOverlay) {
        m_console.draw(m_overlay, width, height);
        return;
    }

    const glm::vec4 titleColor(0.98f, 0.72f, 0.32f, 1.0f);
    const glm::vec4 textColor(0.86f, 0.90f, 0.94f, 1.0f);
    const glm::vec4 dimColor(0.68f, 0.74f, 0.80f, 1.0f);
    const float scale = 0.72f;
    const float lineHeight = m_overlay.lineHeight(scale) + 2.0f;
    float y = 10.0f;
    const float x = 12.0f;

    m_overlay.drawTextShadowed(x, y, titleColor,
                               kCombatEnabled ? kVersionLabel
                                              : "STRIKEFORCE  MILESTONE 2",
                               scale + 0.28f);
    y += lineHeight + 4.0f;

    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "FPS %.0f   frame %.2f ms   cpu %.2f ms",
                  m_stats.framesPerSecond(), m_stats.frameMilliseconds(), m_stats.cpuMilliseconds());
    m_overlay.drawTextShadowed(x, y, textColor, buffer, scale);
    y += lineHeight;

    std::snprintf(buffer, sizeof(buffer),
                  "draws %d (world %d, chars %d, view %d, smoke %d)   tris %d   culled %d   "
                  "shadow draws %d culled %d",
                  m_stats.drawCalls(), m_stats.worldDraws(), m_stats.characterDraws(),
                  m_stats.viewModelDraws(), m_stats.smokeDraws(), m_stats.triangles(),
                  m_stats.entitiesCulled(), m_stats.shadowDrawCalls(), m_stats.shadowCulled());
    m_overlay.drawTextShadowed(x, y, textColor, buffer, scale);
    y += lineHeight;

    std::snprintf(buffer, sizeof(buffer), "preset %s   %dx%d   vsync %s",
                  m_renderer.preset().name.c_str(), width, height,
                  m_window.vsyncEnabled() ? "on" : "off");
    m_overlay.drawTextShadowed(x, y, textColor, buffer, scale);
    y += lineHeight;

    const glm::vec3 feet = m_player.feetPosition();
    const glm::vec3 velocity = m_player.velocity();
    std::snprintf(buffer, sizeof(buffer), "state %s   grounded %s   crouched %s   speed %.1f m/s",
                  playerStateName(m_player.state()), m_player.grounded() ? "yes" : "no",
                  m_player.crouched() ? "yes" : "no",
                  std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z));
    m_overlay.drawTextShadowed(x, y, titleColor, buffer, scale);
    y += lineHeight;

    std::snprintf(buffer, sizeof(buffer), "feet %.2f %.2f %.2f   vy %.2f   yaw %.0f   pitch %.0f",
                  feet.x, feet.y, feet.z, velocity.y, m_player.yaw(), m_player.pitch());
    m_overlay.drawTextShadowed(x, y, dimColor, buffer, scale);
    y += lineHeight;

    std::snprintf(buffer, sizeof(buffer), "collision boxes %zu   deepest penetration %.4f m",
                  m_world.boxCount(), m_world.deepestPenetration(feet, m_player.capsule()));
    m_overlay.drawTextShadowed(x, y, dimColor, buffer, scale);
    y += lineHeight;

    if (!kCombatEnabled) {
        m_console.draw(m_overlay, width, height);
        return;
    }

    const WeaponDefinition& weapon = m_arsenal.current();
    if (m_arsenal.reloading()) {
        std::snprintf(buffer, sizeof(buffer), "%s   RELOADING %.0f%%", weapon.displayName.c_str(),
                      m_arsenal.reloadProgress() * 100.0f);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%s   %d / %d   %s", weapon.displayName.c_str(),
                      m_arsenal.magazineAmmo(), m_arsenal.reserveAmmo(),
                      fireModeName(weapon.fireMode));
    }
    m_overlay.drawTextShadowed(x, y, glm::vec4(1.0f, 0.86f, 0.45f, 1.0f), buffer, scale);
    y += lineHeight;

    std::snprintf(buffer, sizeof(buffer),
                  "shots %d   hits %d   headshots %d   kills %d   damage %.0f   targets alive %d",
                  m_combat.shotsFired(), m_combat.hits(), m_combat.headshots(), m_combat.kills(),
                  m_combat.totalDamage(), m_combat.aliveTargetCount());
    m_overlay.drawTextShadowed(x, y, dimColor, buffer, scale);
    y += lineHeight;

    int botsAlive = 0;
    for (const Bot& bot : m_bots) {
        if (bot.alive()) ++botsAlive;
    }
    std::snprintf(buffer, sizeof(buffer),
                  "health %.0f %s   bots alive %d   bot kills %d   ai %.2f ms/frame (%.3f ms per bot)",
                  m_playerHealth, m_playerAlive ? "" : "(down)", botsAlive, m_botKills,
                  m_botUpdateMs, m_botUpdateMsPerBot);
    m_overlay.drawTextShadowed(x, y, dimColor, buffer, scale);
    y += lineHeight;
    for (size_t i = 0; i < m_bots.size() && i < 3; ++i) {
        std::snprintf(buffer, sizeof(buffer), "bot %zu %s  team %d  hp %.0f  %s  %.1f m%s", i,
                      botStateName(m_bots[i].state()), m_bots[i].team(), m_bots[i].health(),
                      m_bots[i].canSeeTarget() ? (m_bots[i].targetIsPlayer() ? "sees you" : "sees ally") : "no sight",
                      m_bots[i].distanceToTarget(), m_bots[i].alive() ? "" : "  respawning");
        m_overlay.drawTextShadowed(x, y, dimColor, buffer, scale);
        y += lineHeight;
    }

    const char* controls[] = {
        "WASD move   mouse look   Shift sprint   Space jump   Ctrl or C crouch",
        "F1 LOW   F2 MEDIUM   F3 HIGH   F4 debug HUD   F11 fullscreen   F12 screenshot",
        "` console   Esc release mouse / quit",
        "Bomb defusal: G drop   E pick up / plant / defuse   B buy menu   six rounds a half",
    };
    // Sit clear of the wallet and health readout in the bottom left corner, which
    // the hint block used to print straight over.
    float hintY = static_cast<float>(height) - 150.0f - lineHeight * 4.0f;
    for (const char* line : controls) {
        m_overlay.drawTextShadowed(x, hintY, dimColor, line, 0.62f);
        hintY += lineHeight;
    }

    m_console.draw(m_overlay, width, height);
}

void GameApp::drawFrame() {
    const auto profRenderStart = std::chrono::steady_clock::now();
    struct RenderGuard {
        double* target;
        std::chrono::steady_clock::time_point start;
        ~RenderGuard() {
            *target += std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - start)
                           .count();
        }
    } profRender{&m_profRenderMs, profRenderStart};
    // A client does not run the simulation, so the other players' bodies are
    // posed here, from the snapshot history, once per drawn frame.
    if (m_isClient) syncRemotePlayerEntities();
    m_renderer.setViewport(m_window.width(), m_window.height());
    m_stats.beginFrame(nowSeconds());
    m_viewModelDraws = 0;
    m_renderer.renderFrame(m_scene, m_camera, m_stats);
    if (!kCombatEnabled) {
        buildOverlay();
        m_overlay.render(m_renderer.viewportWidth(), m_renderer.viewportHeight());
        m_stats.endFrame();
        return;
    }
    if (m_walkRouteName == "tour") {
        buildOverlay();
        m_overlay.render(m_renderer.viewportWidth(), m_renderer.viewportHeight());
        m_stats.endFrame();
        return;
    }
    // Tracers are a debugging aid, not part of the clean HUD: they follow the
    // same setting as the rest of the overlay.
    if (m_showDebugOverlay) m_lines.render(m_camera);

    // Smoke and flash bursts sit in the world with the depth buffer still live,
    // so a cloud reads as a volume in the level and still hides behind walls.
    drawSmoke();
    m_smokeDrawsThisFrame = m_smoke.puffCount() > 0 ? 1 : 0;

    // Held weapon, built from parts in view space after the depth buffer is
    // cleared so it never clips into the world. The proportions come from the
    // weapon class, so a sniper does not look like a pistol with a long barrel.
    {
        const std::string& weaponId = m_arsenal.current().id;
        const HeldWeapon* held = heldWeaponFor(weaponId);

        const float kick = m_weaponKick * 0.035f;
        const float reload =
            m_arsenal.reloading() ? std::sin(m_arsenal.reloadProgress() * 3.14159f) : 0.0f;
        const glm::vec3 velocity = m_player.velocity();
        const float bob = std::sin(m_footstepTimer * 18.0f) * 0.004f *
                          std::min(1.0f, std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z) / 6.0f);
        const float importedWeapon = held != nullptr && held->material != 0 ? 1.0f : 0.0f;
        const glm::vec3 proceduralBase(0.135f + bob,
                                       -0.165f + kick * 0.4f + bob * 0.6f - reload * 0.12f,
                                       -0.68f + kick + reload * 0.06f);
        const glm::vec3 importedBase(0.240f + bob,
                                     -0.200f + kick * 0.4f + bob * 0.6f - reload * 0.12f,
                                     -0.26f + kick + reload * 0.06f);
        const bool gripOrigin = held && held->gripOrigin;
        glm::vec3 base = glm::mix(proceduralBase, importedBase, importedWeapon);
        if (gripOrigin) base += held->heldBase - glm::vec3(.240f, -.200f, -.26f);
        const float tilt = reload * 28.0f;

        glm::mat4 model(1.0f);
        if (held != nullptr && held->bodyMesh != 0) {
            model = glm::translate(model, base);
            model = glm::rotate(model, glm::radians(tilt), glm::vec3(0.0f, 0.0f, 1.0f));
            model = glm::rotate(model, glm::radians(gripOrigin ? held->heldAngles.x : -5.0f + importedWeapon * 3.0f),
                                glm::vec3(1.0f, 0.0f, 0.0f));
            model = glm::rotate(model, glm::radians(gripOrigin ? held->heldAngles.y : 11.0f - importedWeapon * 9.0f),
                                glm::vec3(0.0f, 1.0f, 0.0f));
            if (gripOrigin && weaponId == "knife")
                model = glm::rotate(model, glm::radians(27.0f), glm::vec3(0.0f, 0.0f, 1.0f));
            model = glm::scale(model, glm::vec3(0.82f));
            const uint32_t bodyMaterial =
                held->material != 0 ? held->material : m_arenaHandles.weaponMaterial;
            ++m_viewModelDraws;
            m_renderer.renderViewModel(m_scene, m_camera, held->bodyMesh, bodyMaterial, model,
                                       true);
            if (held->handsMesh != 0) {
                ++m_viewModelDraws;
                m_renderer.renderViewModel(m_scene, m_camera, held->handsMesh, m_gloveMaterial,
                                           model, false);
            }
        }

        if (m_muzzleFlash > 0.0f && weaponId != "knife" && m_graphics.effectsQuality > 0) {
            const float muzzleZ = held != nullptr ? held->geometry.muzzleZ * 0.82f : -0.55f;
            glm::mat4 flash(1.0f);
            const glm::vec3 muzzle = gripOrigin ? glm::vec3(model * glm::vec4(held->muzzle + glm::vec3(0, 0, -.018f), 1))
                                                : base + glm::vec3(0.0f, 0.0f, muzzleZ - 0.02f);
            flash = glm::translate(flash, muzzle);
            flash = glm::rotate(flash, glm::radians(tilt), glm::vec3(0.0f, 0.0f, 1.0f));
            flash = glm::scale(flash, glm::vec3(0.07f, 0.07f, 0.10f));
            ++m_viewModelDraws;
            m_renderer.renderViewModel(m_scene, m_camera, m_arenaHandles.boxMesh,
                                       m_arenaHandles.targetMaterial, flash, false);
        }
    }

    buildOverlay();
    m_overlay.render(m_renderer.viewportWidth(), m_renderer.viewportHeight());
    m_stats.endFrame();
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

void GameApp::buildHeldWeapons() {
    m_heldWeapons.clear();
    static const char* kWeaponIds[] = {"rifle", "pistol", "smg", "shotgun",
                                       "sniper", "machinegun", "knife"};
    GpuResources& resources = m_renderer.resources();
    const bool useAnisotropy = m_renderer.preset().anisotropy;
    std::size_t totalTriangles = 0;
    for (const char* id : kWeaponIds) {
        HeldWeapon held;
        held.id = id;
        held.bodyMesh = resources.addMesh(buildWeaponMesh(held.id, &held.geometry));
        held.handsMesh = resources.addMesh(buildWeaponHandsMesh(held.id));
        totalTriangles += static_cast<std::size_t>(held.geometry.triangleCount);
        m_heldWeapons.push_back(held);
    }

    // A real weapon mesh replaces the procedural rifle when the file is there.
    // A missing or broken file leaves the procedural rifle in place and says so
    // in the log; it never leaves the player holding nothing.
    const std::string importedPath = fsutil::assetPath("Models/rifle.glb");
    ImportedWeapon imported;
    std::string importError;
    if (fsutil::fileExists(importedPath)) {
        if (loadImportedWeapon(resources, m_scene, importedPath, 0.85f, useAnisotropy, &imported,
                               &importError)) {
            for (HeldWeapon& held : m_heldWeapons) {
                if (held.id == "rifle") {
                    held.bodyMesh = imported.mesh;
                    held.material = imported.material;
                    // The procedural hands were built around the box rifle, so
                    // the imported mesh gets its own set in its own space.
                    held.handsMesh = resources.addMesh(buildImportedRifleHands());
                }
            }
            SF_INFO("Imported weapon '%s': %zu triangles, long axis %s, source length %.3f",
                    importedPath.c_str(), imported.triangles, imported.sourceAxis.c_str(),
                    imported.sourceLength);
            SF_INFO("Imported weapon bore %.2f %.2f %.2f, muzzle %.2f %.2f %.2f, stock %.2f %.2f %.2f",
                    imported.boreDirection.x, imported.boreDirection.y, imported.boreDirection.z,
                    imported.muzzlePoint.x, imported.muzzlePoint.y, imported.muzzlePoint.z,
                    imported.stockPoint.x, imported.stockPoint.y, imported.stockPoint.z);
        } else {
            SF_WARN("Imported weapon '%s' not used: %s", importedPath.c_str(), importError.c_str());
        }
    }

    struct GripAsset {
        const char* id;
        float length;
        glm::vec3 muzzle, support, base;
        glm::vec2 angles;
        bool useSupport;
    };
    const GripAsset staged[] = {
        {"pistol", 0.23f, {0, .063f, -.192f}, {-.018f, -.040f, -.028f}, {.17f, -.205f, -.49f}, {-4, 9}, true},
        {"shotgun", .67f, {0, .080f, -.551f}, {-.009f, .028f, -.255f}, {.21f, -.235f, -.42f}, {-3, 4}, true},
        {"sniper", 1.03f, {-.003f, .245f, -.752f}, {-.005f, .073f, -.34f}, {.25f, -.31f, -.46f}, {-3, 4}, true},
        {"smg", .69f, {0, .079f, -.459f}, {-.008f, .043f, -.235f}, {.22f, -.232f, -.43f}, {-3, 6}, true},
        {"machinegun", 1.12f, {0, .070f, -.838f}, {-.020f, .032f, -.305f}, {.25f, -.280f, -.45f}, {-3, 5}, true},
        {"knife", .40f, {0, 0, -.336f}, {}, {.22f, -.205f, -.47f}, {-12, 19}, false},
    };
    for (const auto& asset : staged) {
        for (auto& held : m_heldWeapons) {
            if (held.id != asset.id) continue;
            const auto path = fsutil::assetPath(std::string("Models/") + asset.id + ".glb");
            ImportedWeapon importedAsset;
            std::string why;
            if (!loadImportedWeapon(resources, m_scene, path, asset.length, useAnisotropy,
                                    &importedAsset, &why, &asset.muzzle)) {
                SF_WARN("Weapon %s: keeping fallback (%s)", asset.id, why.c_str());
                break;
            }
            held.bodyMesh = importedAsset.mesh;
            held.material = importedAsset.material;
            held.handsMesh = resources.addMesh(buildGripHands(asset.support, asset.useSupport));
            held.gripOrigin = true;
            held.muzzle = importedAsset.muzzlePoint;
            held.heldBase = asset.base;
            held.heldAngles = asset.angles;
            SF_INFO("Weapon %s: textured mesh, %zu triangles", asset.id, importedAsset.triangles);
        }
    }

    // Gloves and sleeves: dark fabric, so the hands read as cloth rather than
    // as more gunmetal.
    Material gloves;
    gloves.albedoTexture = resources.addTexture(
        textures::sandbag(256, 4801u, glm::vec3(0.26f, 0.29f, 0.25f)), useAnisotropy);
    gloves.roughness = 0.95f;
    gloves.specular = 0.04f;
    gloves.uvScale = 1.4f;
    gloves.bumpStrength = .38f;
    m_gloveMaterial = m_scene.addMaterial(gloves);

    SF_INFO("Held weapons built: %zu weapons, %zu fallback triangles total, glove material %u",
            m_heldWeapons.size(), totalTriangles, m_gloveMaterial);
}

const GameApp::HeldWeapon* GameApp::heldWeaponFor(const std::string& id) const {
    for (const HeldWeapon& held : m_heldWeapons) {
        if (held.id == id) return &held;
    }
    return nullptr;
}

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
                  "distance %.0f\nrenderscale %.2f\nparticles %d\neffects %d\n",
                  m_sensitivity, m_fieldOfView, m_volume, m_presetName.c_str(), m_options.msaa,
                  m_showDebugOverlay ? "on" : "off", difficultyKey(m_difficulty),
                  m_graphics.shadows ? "on" : "off", m_graphics.shadowMapSize,
                  m_graphics.pointLights, m_graphics.fog ? "on" : "off",
                  m_graphics.anisotropy ? "on" : "off", m_graphics.renderDistance,
                  m_graphics.renderScale, m_graphics.particleQuality,
                  m_graphics.effectsQuality);
    if (!fsutil::writeTextFile(m_settingsPath, buffer)) {
        SF_WARN("Could not write the settings file %s", m_settingsPath.c_str());
    }
}

glm::vec3 GameApp::findLineupSpot() {
    // The line-up used to be pinned at fixed coordinates, which on this map put
    // the rows across a corridor: most figures ended up inside or behind the
    // walls, and the screenshot showed two of them. Instead, find the widest
    // stretch of open floor in the map, stand both rows in the middle of it, and
    // put the camera nine metres back with a clear line to the rows.
    const CapsuleShape capsule = m_player.capsule();
    const float eyeHeight = capsule.height * 0.9f;
    // A capsule standing exactly on the floor registers as touching it, so the
    // test stands it a couple of centimetres up.
    const auto clear = [&](float x, float z) {
        const glm::vec3 feet(x, 0.02f, z);
        return !m_world.overlaps(feet, capsule) &&
               !m_world.overlaps(feet + glm::vec3(0.0f, capsule.height - 0.07f, 0.0f), capsule);
    };
    float bestWidth = 0.0f;
    glm::vec3 best{0.0f, 0.0f, 18.0f};
    for (float z = -22.0f; z <= 22.0f; z += 1.0f) {
        float runStart = 0.0f;
        float runLength = 0.0f;
        float bestRunStart = 0.0f;
        float bestRunLength = 0.0f;
        for (float x = -22.0f; x <= 22.0f; x += 0.5f) {
            const bool open = clear(x, z) && clear(x, z + 3.0f);
            if (open) {
                if (runLength == 0.0f) runStart = x;
                runLength += 0.5f;
                if (runLength > bestRunLength) { bestRunLength = runLength; bestRunStart = runStart; }
            } else {
                runLength = 0.0f;
            }
        }
        if (bestRunLength <= bestWidth) continue;
        const float centre = bestRunStart + bestRunLength * 0.5f;
        const float cameraZ = z + 12.0f;
        if (!clear(centre, cameraZ)) continue;
        const glm::vec3 eye(centre, eyeHeight, cameraZ);
        const glm::vec3 rowEye(centre, eyeHeight, z + 1.5f);
        if (!m_world.lineOfSight(eye, rowEye)) continue;
        bestWidth = bestRunLength;
        best = glm::vec3(centre, 0.0f, z);
    }
    m_lineupHalfWidth = std::max(0.6f, bestWidth * 0.5f - 0.4f);
    SF_INFO("Line-up: %.1f m wide at %.1f,%.1f (%.1f m of clear floor either side)",
            static_cast<double>(bestWidth), static_cast<double>(best.x),
            static_cast<double>(best.z), static_cast<double>(m_lineupHalfWidth));
    return best;
}

void GameApp::spawnBots(int count) {
    const glm::vec3 allySpawns[] = {{-1.5f, 0, 26.5f}, {1.5f, 0, 26.5f}, {-3, 0, 26.5f}, {3, 0, 26.5f}};
    const glm::vec3 defenderSpawns[] = {{0, 0, -26}, {-1.5f, 0, -26.5f}, {1.5f, 0, -26.5f}, {3, 0, -26.5f}, {-3, 0, -26.5f}};
    const int total = std::clamp(count, 0, m_characterLineup ? kLineupCount : kMaxMatchBots);
    // At least one bot has to be an enemy, otherwise a round ends the moment it
    // starts; any bots beyond that split into allies and enemies. The line-up
    // pass splits them evenly so both teams stand in equal rows.
    const int allies = m_characterLineup ? (total + 1) / 2
                                         : total / 2;
    m_allyCount = allies;

    const bool swapped = m_round.sidesSwapped();
    for (const CharacterRig& rig : m_botRigs) {
        for (EntityId id : {rig.head, rig.torso, rig.hips, rig.upperArmLeft, rig.upperArmRight,
                            rig.foreArmLeft, rig.foreArmRight, rig.thighLeft, rig.thighRight,
                            rig.shinLeft, rig.shinRight}) {
            if (id != kInvalidEntity) m_scene.entity(id).renderer.visible = false;
        }
    }
    for (auto& instance : m_botCharacters) m_importedCharacter.hide(m_scene, instance);
    m_botCharacters.clear();
    m_botCharacters.reserve(static_cast<std::size_t>(total));
    m_bots.clear();
    m_botSpawnFeet.clear();
    m_botRigs.clear();
    m_botWalkPhase.clear();
    m_botFall.clear();
    m_botLastFeet.clear();
    m_lineupMotions.clear();
    // One row per team, each figure holding a different state of the animation
    // set, so a single screenshot compares every pose and both silhouettes.
    static const CharacterMotion kLineupMotions[] = {
        CharacterMotion::Idle, CharacterMotion::Walk,   CharacterMotion::Run,
        CharacterMotion::Crouch, CharacterMotion::Shoot, CharacterMotion::Reload,
        CharacterMotion::Death};
    constexpr int kLineupMotionCount = static_cast<int>(sizeof(kLineupMotions) / sizeof(kLineupMotions[0]));
    for (int i = 0; i < total; ++i) {
        Bot bot;
        BotConfig combatConfig = difficultyConfig(m_difficulty);
        combatConfig.respawnTime = 3600.0f; // The next round, not the middle of this one.
        bot.configure(combatConfig);
        const bool attacker = m_characterLineup ? i < allies : (i < allies) != swapped;
        glm::vec3 spot;
        float yaw = 0.0f;
        if (m_characterLineup) {
            const bool allyRow = i < allies;
            const int index = allyRow ? i : i - allies;
            const int rowCount = allyRow ? allies : total - allies;
            // The two rows are staggered so each defender stands just off the
            // shoulder of the ally holding the same pose.
            // Spacing fitted to the clear width the map actually offers, so every
            // figure in the row stands in the open instead of inside a wall.
            const float spacing = std::min(1.7f, 2.0f * m_lineupHalfWidth /
                                                     std::max(1.0f, static_cast<float>(rowCount - 1)));
            const float rowOffset = allyRow ? 0.0f : 0.35f;
            const glm::vec3 base = m_lineupSpot;
            spot = glm::vec3(base.x + (static_cast<float>(index) - 0.5f * static_cast<float>(rowCount - 1)) * spacing +
                                 rowOffset,
                             base.y, base.z + (allyRow ? 3.0f : 0.0f));
            yaw = 90.0f;
            m_lineupMotions.push_back(kLineupMotions[index % kLineupMotionCount]);
        } else {
            const int slot = i < allies ? i : i - allies;
            spot = attacker ? (swapped && slot == 4 ? m_spawnPoint.feetPosition : allySpawns[slot])
                            : (swapped ? defenderSpawns[slot + 1] : defenderSpawns[slot]);
            yaw = attacker ? m_spawnPoint.yawDegrees : 90.0f;
        }
        bot.spawn(spot, yaw);
        m_botSpawnFeet.push_back(spot);
        // Allies share the player side; both teams use the same AI.
        bot.setTeam(attacker ? RoundManager::kAttackingTeam : RoundManager::kDefendingTeam);
        bot.setRepathPhase(0.07f * static_cast<float>(i));
        m_bots.push_back(bot);

        char prefix[32];
        std::snprintf(prefix, sizeof(prefix), "bot-%d", i);
        CharacterRig rig;
        CharacterModel::build(m_scene, m_characterMeshes,
                              m_uniforms[bot.team() == kPlayerTeam ? 0 : 1], m_uniforms[2], prefix, &rig);
        if (m_useImportedCharacter) {
            for (EntityId id : {rig.head, rig.torso, rig.hips, rig.upperArmLeft, rig.upperArmRight,
                                rig.foreArmLeft, rig.foreArmRight, rig.thighLeft, rig.thighRight,
                                rig.shinLeft, rig.shinRight}) {
                if (id != kInvalidEntity) m_scene.entity(id).renderer.visible = false;
            }
            m_botCharacters.emplace_back();
            const auto* rifle = heldWeaponFor("rifle");
            m_importedCharacter.spawn(m_scene, m_botCharacters.back(), !attacker,
                                      rifle && rifle->material ? rifle->bodyMesh : 0,
                                      rifle && rifle->material ? rifle->material : m_arenaHandles.weaponMaterial);
        }
        m_botRigs.push_back(rig);
        m_botWalkPhase.push_back(0.0f);
        m_botFall.push_back(0.0f);
        m_botLastFeet.push_back(spot);
    }
    // Every bot now buys a weapon from the same table the player does, and the
    // mesh in its hands follows that choice.
    assignBotWeapons();
    if (m_bombCarrier >= 0) m_bombCarrier = -2;
    if (m_round.bomb() == BombState::Carried && !m_characterLineup)
        m_bombCarrier = swapped ? (allies < total ? allies : -2) : -1;
    syncBotEntities();
    SF_INFO("Bots: %d spawned, navigation mesh %dx%d cells (%d walkable)", total, m_nav.width(),
            m_nav.depth(), m_nav.walkableCellCount());
}

void GameApp::updateBots(float stepSeconds) {
    const auto started = std::chrono::steady_clock::now();

    const glm::vec3 velocity = m_player.velocity();
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);

    m_actors.clear();
    ActorView playerActor;
    playerActor.feet = m_player.feetPosition();
    playerActor.eye = m_player.eyePosition();
    playerActor.team = playerRole();
    playerActor.alive = m_playerAlive;
    playerActor.isPlayer = true;
    playerActor.madeNoise = m_muzzleFlash > 0.0f || speed > 6.2f;
    playerActor.noisePosition = playerActor.feet;
    m_actors.push_back(playerActor);
    for (const Bot& bot : m_bots) {
        ActorView actor;
        actor.feet = bot.feetPosition();
        actor.eye = bot.eyePosition();
        actor.team = bot.team();
        actor.alive = bot.alive();
        actor.madeNoise = false;
        actor.noisePosition = bot.feetPosition();
        m_actors.push_back(actor);
    }

    m_botShots.clear();
    const bool roundLive = m_round.phase() == RoundPhase::Live;
    for (Bot& bot : m_bots) bot.setSmokeField(&m_grenades.clouds());

    // Footsteps and reloads placed at the bot that made them: this is what lets
    // a player hear someone coming round a corner, and from which side.
    if (m_botStepTimers.size() != m_bots.size()) {
        m_botStepTimers.assign(m_bots.size(), 0.0f);
        m_botReloading.assign(m_bots.size(), false);
    }
    for (std::size_t i = 0; i < m_bots.size(); ++i) {
        Bot& bot = m_bots[i];
        if (!bot.alive()) {
            m_botStepTimers[i] = 0.0f;
            m_botReloading[i] = false;
            continue;
        }
        const glm::vec3 velocity = bot.velocity();
        const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
        if (speed > 0.6f) {
            m_botStepTimers[i] += stepSeconds;
            // Faster movement, quicker steps: a sprinting bot gives itself away.
            const float interval = std::clamp(1.9f / std::max(speed, 1.0f), 0.30f, 0.60f);
            if (m_botStepTimers[i] >= interval) {
                m_botStepTimers[i] = 0.0f;
                m_audio.playAt(SoundId::Footstep, bot.feetPosition(), 0.55f,
                               0.92f + 0.12f * static_cast<float>((i * 37u) % 5u) / 5.0f);
            }
        } else {
            m_botStepTimers[i] = 0.0f;
        }
        const bool reloading = bot.state() == BotState::Reload;
        if (reloading && !m_botReloading[i]) {
            m_audio.playAt(SoundId::Reload, bot.feetPosition(), 0.55f);
        }
        m_botReloading[i] = reloading;
    }
    for (size_t i = 0; i < m_bots.size(); ++i) {
        std::vector<BotShot>* shots = roundLive ? &m_botShots : nullptr;
        m_bots[i].update(stepSeconds, m_nav, m_world, m_actors, static_cast<int>(i) + 1, shots);
    }
    // What the side knows, as opposed to what each bot can see. A bot that saw an
    // enemy passes the position on, and a teammate with no line of sight of its own
    // turns to cover it instead of walking blind.
    for (SquadIntel& intel : m_squadIntel) intel.update(static_cast<float>(stepSeconds));
    for (size_t i = 0; i < m_bots.size(); ++i) {
        if (!m_bots[i].alive() || !m_bots[i].canSeeTarget()) continue;
        const int team = std::clamp(m_bots[i].team(), 0, 1);
        m_squadIntel[team].report(m_bots[i].lastKnownTargetPosition(), static_cast<int>(i));
    }
    for (size_t i = 0; i < m_bots.size(); ++i) {
        if (!m_bots[i].alive() || m_bots[i].canSeeTarget()) continue;
        const int team = std::clamp(m_bots[i].team(), 0, 1);
        EnemyContact contact;
        if (!m_squadIntel[team].freshest(m_bots[i].feetPosition(), 1.5f,
                                         m_bots[i].config().calloutRange, static_cast<int>(i),
                                         &contact)) {
            continue;
        }
        m_bots[i].noteTeammateContact(contact.position, contact.age);
    }
    // A bot that cannot win the next second takes the fight away: smoke between
    // itself and the enemy, thrown from its own hand along its own line.
    for (Bot& bot : m_bots) {
        if (!bot.alive() || !bot.wantsSmoke()) continue;
        const glm::vec3 origin = bot.eyePosition();
        glm::vec3 toEnemy = bot.lastKnownTargetPosition() - origin;
        const float smokeRange = glm::length(toEnemy);
        if (smokeRange < 0.5f) continue;
        toEnemy = toEnemy / smokeRange;
        const glm::vec3 direction = glm::normalize(toEnemy + glm::vec3(0.0f, 0.18f, 0.0f));
        // A cloud that lands on the site the round is being fought over fogs the
        // side's own entry as well as the enemy's, so it is not thrown there.
        // Judged on where it lands, not where it was aimed.
        const glm::vec3 smokeLanding = origin + direction * (smokeRange * kLobLandingFraction);
        if (glm::length(smokeLanding - bombTargetPosition()) < kSmokeSiteKeepOut) continue;
        if (m_grenades.throwGrenade(GrenadeKind::Smoke, origin + direction * 0.45f, direction,
                                    bot.team(), false)) {
            bot.noteSmokeThrown();
            SF_INFO("Bot smoke thrown at %.1f,%.1f,%.1f", origin.x, origin.y, origin.z);
        }
    }

    // A flash worth throwing: an enemy this bot knows about but cannot see, on the
    // way to where it is going, with nobody of its own side inside the burst. The
    // judgement lives in the bot; the ally check needs the whole side, so it
    // happens here.
    for (size_t i = 0; i < m_bots.size(); ++i) {
        Bot& bot = m_bots[i];
        if (!bot.alive()) continue;
        const glm::vec3 target = bot.lastKnownTargetPosition();
        // A flash is 16 m of blindness for anyone in sight of it, so the question
        // is not just the enemy: it is who else is inside that sphere, measured
        // where the grenade will actually pop rather than where the enemy stands.
        // A flat lob lands well short of what it was thrown at, and judging the
        // throw by the target's position blinds the thrower's own side instead.
        const glm::vec3 origin0 = bot.eyePosition();
        glm::vec3 aim = target - origin0;
        const float aimRange = glm::length(aim);
        if (aimRange < 0.5f) continue;
        aim = aim / aimRange;
        const glm::vec3 burstEstimate = origin0 + aim * (aimRange * kLobLandingFraction);
        bool allyInBurst = false;
        bool enemyInBurst = false;
        for (size_t j = 0; j < m_bots.size(); ++j) {
            if (j == i || !m_bots[j].alive()) continue;
            const float distance =
                glm::length(m_bots[j].feetPosition() - burstEstimate);
            if (distance > m_grenades.spec().flashRadius) continue;
            if (m_bots[j].team() == bot.team()) allyInBurst = true;
            else enemyInBurst = true;
        }
        // Throwing a flash that catches only your own side is worse than not
        // throwing it, so it needs an enemy in the sphere and no ally.
        if (!enemyInBurst) continue;
        if (!bot.wantsFlash(allyInBurst)) continue;
        const glm::vec3 origin = bot.eyePosition();
        glm::vec3 toTarget = target - origin;
        const float range = glm::length(toTarget);
        if (range < 0.5f) continue;
        toTarget = toTarget / range;
        const glm::vec3 direction = glm::normalize(toTarget + glm::vec3(0.0f, 0.10f, 0.0f));
        if (m_grenades.throwGrenade(GrenadeKind::Flash, origin + direction * 0.45f, direction,
                                    bot.team(), false)) {
            bot.noteFlashThrown(target);
            SF_INFO("BOT_FLASH team=%d range=%.1f at %.1f,%.1f,%.1f", bot.team(),
                    static_cast<double>(range), origin.x, origin.y, origin.z);
        }
    }

    const auto finished = std::chrono::steady_clock::now();
    m_botUpdateMs = std::chrono::duration<double, std::milli>(finished - started).count();
    m_botUpdateMsPerBot = m_bots.empty() ? 0.0 : m_botUpdateMs / static_cast<double>(m_bots.size());
    m_botUpdateMsMax = std::max(m_botUpdateMsMax, m_botUpdateMs);

    resolveBotShots(stepSeconds);
    syncBotEntities(stepSeconds);
    syncRemotePlayerEntities();
}

glm::vec3 GameApp::bombTargetPosition() const {
    return m_bombPlan.site == 1 ? m_bombSites.siteB : m_bombSites.siteA;
}

void GameApp::updateBombPlan(float stepSeconds) {
    m_bombPlanTimer -= stepSeconds;
    if (m_bombPlanTimer > 0.0f) return;
    // Twice a second would chase noise; every few seconds is enough for a carrier
    // to change its mind once and commit.
    m_bombPlanTimer = 3.0f;

    glm::vec3 carrierFeet = m_player.feetPosition();
    if (m_bombCarrier >= 0 && static_cast<size_t>(m_bombCarrier) < m_bots.size()) {
        carrierFeet = m_bots[static_cast<size_t>(m_bombCarrier)].feetPosition();
    } else if (m_round.bomb() == BombState::Dropped) {
        carrierFeet = m_bombPosition;
    }

    const auto report = [&](const glm::vec3& site) {
        SiteReport report;
        report.position = site;
        std::vector<glm::vec3> path;
        if (m_nav.valid() && m_nav.findPath(m_nav.nearestWalkable(carrierFeet),
                                            m_nav.nearestWalkable(site), &path)) {
            report.pathDistance = walkedDistance(path, carrierFeet, site);
        } else {
            report.pathDistance = glm::length(site - carrierFeet);
        }
        for (const Bot& bot : m_bots) {
            if (!bot.alive() || bot.team() != RoundManager::kAttackingTeam) continue;
            if (glm::length(bot.feetPosition() - site) <= kSiteInfluenceRadius) {
                ++report.livingTeammatesNear;
            }
            // What the attacking side actually knows: where one of its own last
            // saw a defender. A defender nobody has seen does not count.
            if (!bot.hasTarget()) continue;
            const glm::vec3 seen = bot.lastKnownTargetPosition();
            if (glm::length(seen - site) <= kSiteInfluenceRadius) ++report.knownEnemiesNear;
            if (glm::length(seen - site) <= kSiteHoldRadius) report.compromised = true;
        }
        if (m_playerAlive) {
            if (playerRole() == RoundManager::kAttackingTeam &&
                glm::length(m_player.feetPosition() - site) <= kSiteInfluenceRadius) {
                ++report.livingTeammatesNear;
            }
        }
        return report;
    };

    const BombPlan fresh = planBombSite(report(m_bombSites.siteA), report(m_bombSites.siteB));
    if (m_forcedBombSite >= 0) {
        m_bombPlan = fresh;
        m_bombPlan.site = m_forcedBombSite;
        m_bombPlanValid = true;
        return;
    }
    const bool changed = !m_bombPlanValid || fresh.site != m_bombPlan.site;
    if (!m_bombPlanValid || shouldSwitchBombSite(m_bombPlan, fresh)) {
        m_bombPlan = fresh;
        m_bombPlanValid = true;
    } else {
        // Keep the current site but take the fresher scores, so the next
        // comparison is against what is true now.
        const int site = m_bombPlan.site;
        m_bombPlan = fresh;
        m_bombPlan.site = site;
    }
    if (changed) {
        SF_INFO("Bomb plan: site %s (A %.2f, B %.2f) - %s", m_bombPlan.site == 0 ? "A" : "B",
                m_bombPlan.scoreA.total, m_bombPlan.scoreB.total, m_bombPlan.reason);
    }
}

uint32_t GameApp::botWeaponMesh(const std::string& weaponId) {
    const auto found = m_botWeaponMeshes.find(weaponId);
    if (found != m_botWeaponMeshes.end()) return found->second;
    GpuResources& resources = m_renderer.resources();
    const uint32_t mesh = resources.addMesh(buildWeaponMesh(weaponId));
    m_botWeaponMeshes[weaponId] = mesh;
    return mesh;
}

float GameApp::botWeaponReach(const std::string& weaponId) {
    const auto found = m_botWeaponReach.find(weaponId);
    if (found != m_botWeaponReach.end()) return found->second;
    WeaponGeometry geometry;
    buildWeaponMesh(weaponId, &geometry);
    const float reach = std::max(-geometry.muzzleZ, 0.15f);
    m_botWeaponReach[weaponId] = reach;
    return reach;
}

void GameApp::assignBotWeapons() {
    if (m_botMoney.size() != m_bots.size()) {
        m_botMoney.assign(m_bots.size(), m_economy.rules().startingMoney);
    }
    const int startingMoney = m_economy.rules().startingMoney;
    for (std::size_t i = 0; i < m_bots.size(); ++i) {
        int& wallet = m_botMoney[i];
        if (wallet < 0) wallet = startingMoney;
        const std::string weaponId = selectBotWeapon(m_weaponDatabase, m_difficulty, wallet,
                                                     static_cast<unsigned>(i) * 2654435761u);
        const WeaponDefinition* weapon = m_weaponDatabase.find(weaponId);
        if (!weapon) continue;
        // A bot pays for its gun out of its own wallet, the same way the player
        // does at the buy menu.
        wallet = m_economy.clampMoney(wallet - weapon->price);
        m_bots[i].setWeapon(*weapon);
        if (i < m_botCharacters.size() && m_botCharacters[i].weapon != kInvalidEntity) {
            m_botCharacters[i].weaponReach = botWeaponReach(weapon->id);
            Entity& entity = m_scene.entity(m_botCharacters[i].weapon);
            entity.renderer.mesh = botWeaponMesh(weapon->id);
            entity.renderer.material = m_arenaHandles.weaponMaterial;
            entity.renderer.visible = true;
        }
        SF_INFO("Bot %zu buys %s ($%d left, level %s)", i, weapon->id.c_str(), wallet,
                difficultyName(m_difficulty));
    }
}

void GameApp::resolveBotShots(float stepSeconds) {
    (void)stepSeconds;
    for (const BotShot& shot : m_botShots) {
        ++m_botShotsFired;

        // A bot's shot goes through the same resolver the player's does: same
        // raycast, same head and body hitboxes, same friendly-fire rule. Only the
        // numbers differ, because a bot's aim error already stands in for spread.
        std::vector<HitTarget> bodies;
        bodies.reserve(m_bots.size() + 1);
        if (m_playerAlive) {
            bodies.push_back(HitTarget::humanoid(kPlayerHitHandle, playerRole(), true,
                                                 m_player.feetPosition(),
                                                 m_player.capsule().radius,
                                                 m_player.capsule().height));
        }
        for (size_t i = 0; i < m_bots.size(); ++i) {
            if (!m_bots[i].alive()) continue;
            // The muzzle sits inside the shooter's own capsule, so the shooter
            // must not be a body its own shot can reach.
            if (static_cast<int>(i) == shot.shooter) continue;
            bodies.push_back(HitTarget::humanoid(static_cast<int>(i), m_bots[i].team(), true,
                                                 m_bots[i].feetPosition(),
                                                 m_bots[i].config().bodyRadius,
                                                 m_bots[i].config().bodyHeight));
        }

        ShotRequest request;
        request.fired = true;
        request.pellets = shot.pellets;
        request.spreadDegrees = shot.spreadDegrees;
        request.damage = shot.damage;
        request.headshotMultiplier = shot.headshotMultiplier;
        request.range = shot.range;
        request.falloffStart = shot.falloffStart;
        request.falloffEnd = shot.falloffEnd;
        request.falloffMin = shot.falloffMin;

        const ShotOutcome outcome = m_combat.resolveShot(request, shot.origin, shot.direction,
                                                         m_world, nullptr, bodies, shot.team, false);

        for (const TargetHit& hit : outcome.targetHits) {
            if (hit.handle == kPlayerHitHandle) {
                ++m_botShotsOnPlayer;
                m_botDamageToPlayer += hit.damage;
                damagePlayer(hit.damage, shot.origin);
                continue;
            }
            if (hit.handle < 0 || static_cast<size_t>(hit.handle) >= m_bots.size()) continue;
            Bot& bot = m_bots[static_cast<size_t>(hit.handle)];
            if (!bot.alive()) continue;
            const bool killed = bot.applyDamage(hit.damage);
            if (killed) {
                SF_INFO("Bot %d down (%s), dropped %s", hit.handle,
                        bot.team() != playerRole() ? "enemy" : "ally", bot.weaponId().c_str());
                // What it was carrying is what it leaves on the floor.
                if (!bot.weaponId().empty()) {
                    dropWeapon(bot.weaponId(), bot.feetPosition(), bot.magazineAmmo());
                }
            }
        }

        // The shot comes from the bot's muzzle, so it is quieter and panned to
        // the side it was fired from.
        m_audio.playAt(weaponShotSound(shot.weaponId), shot.origin,
                       std::clamp(0.85f - glm::length(shot.origin - m_player.eyePosition()) * 0.008f,
                                  0.08f, 0.85f),
                       0.92f + 0.1f * static_cast<float>(m_randomState % 5) / 5.0f);

        if (m_showDebugOverlay) {
            m_lines.addLine(shot.origin, outcome.impactPoint, glm::vec4(1.0f, 0.72f, 0.36f, 0.5f));
        }
    }
}

void GameApp::damagePlayer(float amount, const glm::vec3& fromPosition) {
    (void)fromPosition;
    if (!m_playerAlive) return;
    if (m_playerArmour > 0.0f) {
        const float absorbed = std::min(m_playerArmour, amount * 0.5f);
        m_playerArmour -= absorbed;
        amount -= absorbed;
    }
    m_playerHealth -= amount;
    if (m_playerHealth > 0.0f) return;
    m_playerHealth = 0.0f;
    m_playerAlive = false;
    if (m_bombCarrier == -1) dropBombAt(m_player.feetPosition());
    SF_INFO("Player killed");
}

void GameApp::syncBotEntities(float stepSeconds) {
    const auto profPoseStart = std::chrono::steady_clock::now();
    struct PoseGuard {
        double* target;
        std::chrono::steady_clock::time_point start;
        ~PoseGuard() {
            *target += std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - start)
                           .count();
        }
    } profPose{&m_profPoseMs, profPoseStart};
    for (size_t i = 0; i < m_bots.size() && i < m_botRigs.size(); ++i) {
        const Bot& bot = m_bots[i];
        const bool imported = m_useImportedCharacter && i < m_botCharacters.size();
        CharacterInstance* instance = imported ? &m_botCharacters[i] : nullptr;
        if (!bot.alive()) {
            // Fall over where they died, then stay down until the round resets.
            m_botFall[i] = std::min(1.0f, m_botFall[i] + 0.06f);
        } else {
            m_botFall[i] = 0.0f;
            const glm::vec3 delta = bot.feetPosition() - m_botLastFeet[i];
            m_botWalkPhase[i] += std::sqrt(delta.x * delta.x + delta.z * delta.z) * 4.2f;
            m_botLastFeet[i] = bot.feetPosition();
        }
        if (!instance) {
            CharacterModel::pose(m_scene, m_botRigs[i], bot.feetPosition(), bot.yawDegrees(),
                                 m_botWalkPhase[i], m_botFall[i]);
            continue;
        }
        if (m_characterLineup && i < m_lineupMotions.size()) {
            m_importedCharacter.pose(m_scene, *instance, bot.feetPosition(), bot.yawDegrees(),
                                     m_lineupMotions[i], m_lineupTime);
            continue;
        }
        // The pose follows what the bot actually did this step: its speed, its
        // reload state, the shots it fired, and whether it is still alive.
        const glm::vec3 velocity = bot.velocity();
        const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
        CharacterMotion motion = CharacterMotion::Idle;
        if (!bot.alive()) {
            motion = CharacterMotion::Death;
        } else if (bot.shotsFired() > static_cast<int>(instance->shots)) {
            instance->shots = static_cast<unsigned>(bot.shotsFired());
            instance->time = 0.0f;
            motion = CharacterMotion::Shoot;
        } else if (instance->motion == CharacterMotion::Shoot && instance->time < 0.13f) {
            motion = CharacterMotion::Shoot;
        } else if (bot.state() == BotState::Reload) {
            motion = CharacterMotion::Reload;
        } else if (speed > 2.8f) {
            motion = CharacterMotion::Run;
        } else if (speed > 0.25f) {
            motion = CharacterMotion::Walk;
        }
        if (motion != instance->motion) {
            instance->motion = motion;
            instance->time = 0.0f;
        } else {
            instance->time += stepSeconds;
        }
        // A body that has finished falling is not going to move again until the
        // round resets, so its skeleton stops being recomputed: the corpse keeps
        // the pose and the transform it fell into.
        if (motion == CharacterMotion::Death && m_botFall[i] >= 1.0f) continue;
        m_importedCharacter.pose(m_scene, *instance, bot.feetPosition(), bot.yawDegrees(),
                                 motion, instance->time);
    }
}

bool GameApp::playerAtBombSite() const {
    return glm::length(m_player.feetPosition() - m_bombSites.siteA) <= 2.6f ||
           glm::length(m_player.feetPosition() - m_bombSites.siteB) <= 2.6f;
}

bool GameApp::playerAtBomb() const {
    return glm::length(m_player.feetPosition() - m_bombPosition) <= 2.2f &&
           m_world.lineOfSight(m_player.eyePosition(), m_bombPosition + glm::vec3(0,.12f,0));
}

glm::vec3 GameApp::flankWaypoint(const glm::vec3& site) {
    // A point wide of the halfway mark between spawn and site: the second element
    // takes a different line in without ever stopping on it.
    if (m_flankWaypointSite == m_bombPlan.site && m_flankWaypointSet) return m_flankWaypoint;
    glm::vec3 approach = site - m_spawnPoint.feetPosition;
    approach.y = 0.0f;
    if (glm::length(approach) < 1.0f) approach = glm::vec3(1.0f, 0.0f, 0.0f);
    approach = glm::normalize(approach);
    glm::vec3 side = glm::cross(approach, glm::vec3(0.0f, 1.0f, 0.0f));
    side = glm::length(side) < 1e-3f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::normalize(side);
    const float span = glm::length(site - m_spawnPoint.feetPosition);
    const glm::vec3 mid = m_spawnPoint.feetPosition + approach * (span * 0.55f);
    m_flankWaypoint = m_nav.nearestWalkable(mid + side * kFlankWidth);
    m_flankWaypointSite = m_bombPlan.site;
    m_flankWaypointSet = true;
    SF_INFO("ENTRY waypoint for site %c at %.1f,%.1f,%.1f", m_bombPlan.site == 0 ? 'A' : 'B',
            m_flankWaypoint.x, m_flankWaypoint.y, m_flankWaypoint.z);
    return m_flankWaypoint;
}

const std::vector<glm::vec3>& GameApp::postPlantHolds() {
    // Worked out once per plant: a ring of points around the bomb that can see it,
    // ordered by how much cover they have from the defenders' side. A defuser has
    // to be visible to be shot, and the man watching him should not be standing in
    // the open doing it.
    if (m_postPlantHoldsReady) return m_postPlantHolds;
    m_postPlantHolds.clear();
    m_postPlantHoldsReady = true;
    glm::vec3 approach = m_spawnPoint.feetPosition - m_bombPosition;
    approach.y = 0.0f;
    if (glm::length(approach) < 1.0f) approach = glm::vec3(1.0f, 0.0f, 0.0f);
    approach = glm::normalize(approach);
    const glm::vec3 bombEye = m_bombPosition + glm::vec3(0.0f, 0.12f, 0.0f);
    const float eyeHeight = m_player.eyePosition().y - m_player.feetPosition().y;
    struct Candidate {
        glm::vec3 point;
        int cover;
        float distance;
    };
    std::vector<Candidate> candidates;
    for (int step = 0; step < 16; ++step) {
        const float angle = static_cast<float>(step) * 6.2831853f / 16.0f;
        const glm::vec3 dir(std::cos(angle), 0.0f, std::sin(angle));
        for (float radius : {8.0f, 11.0f}) {
            const glm::vec3 point = m_nav.nearestWalkable(m_bombPosition + dir * radius);
            const float distance = glm::length(point - m_bombPosition);
            if (distance < 6.0f || distance > 13.0f) continue;
            const glm::vec3 eye = point + glm::vec3(0.0f, eyeHeight, 0.0f);
            if (!m_world.lineOfSight(eye, bombEye)) continue;
            // Cover from the defenders' side: something between the point and the
            // direction they come from.
            const bool blocked = !m_world.lineOfSight(eye, eye + approach * 14.0f);
            candidates.push_back({point, blocked ? 1 : 0, distance});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        if (a.cover != b.cover) return a.cover > b.cover;
        return a.distance < b.distance;
    });
    for (const Candidate& candidate : candidates) {
        bool tooClose = false;
        for (const glm::vec3& taken : m_postPlantHolds) {
            if (glm::length(taken - candidate.point) < 4.0f) tooClose = true;
        }
        if (!tooClose) m_postPlantHolds.push_back(candidate.point);
    }
    SF_INFO("POSTPLANT_HOLDS %zu points around the bomb", m_postPlantHolds.size());
    return m_postPlantHolds;
}

void GameApp::placeBombVisual(bool visible) {
    if (m_bombEntity == kInvalidEntity) return;
    Entity& bomb = m_scene.entity(m_bombEntity);
    const glm::vec3 at = visible ? m_bombPosition + glm::vec3(0.0f, 0.12f, 0.0f)
                                 : glm::vec3(0.0f, -200.0f, 0.0f);
    bomb.transform.position = at;
    bomb.worldBoundsCenter = at;
    if (m_bombLampEntity != kInvalidEntity) {
        Entity& lamp = m_scene.entity(m_bombLampEntity);
        lamp.transform.position = at + glm::vec3(0.0f, 0.16f, 0.0f);
        lamp.worldBoundsCenter = lamp.transform.position;
    }
}

void GameApp::dropBombAt(const glm::vec3& at) {
    if (!m_round.dropBomb()) return;
    m_dropper = m_bombCarrier;
    m_bombCarrier = -2;
    m_pickupCooldown = 1.0f;
    m_bombPosition = m_nav.nearestWalkable(at);
    placeBombVisual(true);
    SF_INFO("Bomb dropped at %.1f %.1f %.1f", m_bombPosition.x, m_bombPosition.y, m_bombPosition.z);
}

bool GameApp::canUseBomb() const {
    if (!m_playerAlive || m_round.phase() != RoundPhase::Live) return false;
    if (playerRole() == RoundManager::kDefendingTeam)
        return m_round.bomb() == BombState::Planted && playerAtBomb();
    if (m_round.bomb() == BombState::Dropped) return playerAtBomb();
    return m_round.bomb() == BombState::Carried && m_bombCarrier == -1 && playerAtBombSite();
}

void GameApp::beginRoundSpawns() {
    const bool swapped = m_round.sidesSwapped();
    const auto feet = swapped ? glm::vec3(0,0,-26) : m_spawnPoint.feetPosition;
    const float yaw = swapped ? 90.0f : m_spawnPoint.yawDegrees;
    m_player.teleport(feet, yaw, m_spawnPoint.pitchDegrees);
    m_previousEyePosition = m_player.eyePosition();
    m_previousYawDegrees = m_player.yaw();
    m_previousPitchDegrees = m_player.pitch();
    m_playerHealth = 100;
    m_playerAlive = true;
    clearGroundWeapons();
    // Grenades are bought per round like the rest of the kit.
    m_smokeGrenades = 0;
    m_flashGrenades = 0;
    m_grenades.clear();
    m_flashVisuals.clear();
    m_flashBlind = 0.0f;
    m_flashPeak = 0.0f;
    m_bombCarrier = swapped ? (static_cast<std::size_t>(m_allyCount) < m_bots.size() ? m_allyCount : -2) : -1;
    m_attackArrivals.assign(m_bots.size(), -1.0f);
    m_postPlantClock = -1.0f;
    m_firstDefenderAtBomb = -1.0f;
    m_postPlantLogged = false;
    m_postPlantHoldsReady = false;
    m_postPlantHolds.clear();
    m_flankWaypointSet = false;
    m_firstArrivalLogged = false;
    m_dropper = -2;
    m_pickupCooldown = 0;
    placeBombVisual(false);
    for (size_t i = 0; i < m_bots.size(); ++i) {
        const auto spot = m_botSpawnFeet[i];
        const bool attacker = (static_cast<int>(i) < m_allyCount) != swapped;
        m_bots[i].spawn(spot, attacker ? m_spawnPoint.yawDegrees : 90.0f);
        m_bots[i].setTeam(attacker ? RoundManager::kAttackingTeam : RoundManager::kDefendingTeam);
        m_botFall[i] = 0.0f;
        m_botLastFeet[i] = spot;
        if (i < m_botCharacters.size()) {
            m_botCharacters[i].time = 0;
            m_botCharacters[i].shots = static_cast<unsigned>(m_bots[i].shotsFired());
            m_botCharacters[i].motion = CharacterMotion::Idle;
        }
    }
    syncBotEntities();
    SF_INFO("Round %d begins: %s, player %s", m_round.roundNumber(), roundPhaseName(m_round.phase()),
            swapped ? "defender" : "attacker");
}

void GameApp::updateRound(float stepSeconds) {
    const int roundBefore = m_round.roundNumber();
    const bool wasSwapped = m_round.sidesSwapped();
    const auto phaseBefore = m_round.phase();
    const bool live = phaseBefore == RoundPhase::Live;
    RoundInput input;
    input.aliveAttackers = m_playerAlive && playerRole() == RoundManager::kAttackingTeam;
    input.aliveDefenders = m_playerAlive && playerRole() == RoundManager::kDefendingTeam;
    for (const auto& bot : m_bots) {
        if (!bot.alive()) continue;
        if (bot.team() == RoundManager::kAttackingTeam) ++input.aliveAttackers;
        else ++input.aliveDefenders;
    }
    glm::vec3 plantFeet = m_player.feetPosition();
    // Which connected player is carrying the bomb, 0 when none is. The round
    // only knows that somebody carries it; this is who.
    if (m_bombPlayerCarrier != 0) {
        bool stillThere = false;
        for (const RemotePlayer& remote : m_remotePlayers) {
            if (remote.id == static_cast<std::uint32_t>(m_bombPlayerCarrier) && remote.alive) {
                stillThere = true;
                plantFeet = remote.controller.feetPosition();
            }
        }
        if (!stillThere) {
            // The carrier is gone: the bomb goes where they fell.
            const glm::vec3 at = plantFeet;
            if (m_round.bomb() == BombState::Carried) {
                m_bombPlayerCarrier = 0;
                m_bombCarrier = -2;
                dropBombAt(at);
            } else {
                m_bombPlayerCarrier = 0;
            }
        }
    }
    if (live) {
        m_pickupCooldown = std::max(0.0f, m_pickupCooldown - stepSeconds);
        if (m_bombCarrier >= 0 && !m_bots[static_cast<size_t>(m_bombCarrier)].alive())
            dropBombAt(m_bots[static_cast<size_t>(m_bombCarrier)].feetPosition());
        if (m_round.bomb() == BombState::Dropped) {
            int pickup = -2;
            if (m_playerAlive && playerRole() == RoundManager::kAttackingTeam && playerAtBomb() &&
                m_window.input().keyDown(Key::E) && (m_dropper != -1 || m_pickupCooldown <= 0)) pickup = -1;
            for (size_t i = 0; pickup == -2 && i < m_bots.size(); ++i) {
                const auto& bot = m_bots[i];
                if (bot.alive() && bot.team() == RoundManager::kAttackingTeam &&
                    (m_dropper != static_cast<int>(i) || m_pickupCooldown <= 0) &&
                    glm::length(bot.feetPosition()-m_bombPosition) < 1.6f &&
                    m_world.lineOfSight(bot.eyePosition(),m_bombPosition+glm::vec3(0,.12f,0))) pickup = static_cast<int>(i);
            }
            if (pickup == -2) {
                for (const RemotePlayer& remote : m_remotePlayers) {
                    if (!remote.alive || remote.team != RoundManager::kAttackingTeam) continue;
                    if (!remote.useHeld) continue;
                    if (glm::length(remote.controller.feetPosition() - m_bombPosition) > 2.2f) continue;
                    if (!m_world.lineOfSight(remote.controller.eyePosition(),
                                             m_bombPosition + glm::vec3(0.0f, 0.12f, 0.0f))) {
                        continue;
                    }
                    pickup = -3;
                    m_bombPlayerCarrier = static_cast<int>(remote.id);
                    break;
                }
            }
            if (pickup != -2 && m_round.pickUpBomb()) {
                if (pickup >= 0 || pickup == -1) m_bombCarrier = pickup;
                if (pickup == -3) m_bombCarrier = -2;
                placeBombVisual(false);
                SF_INFO("Bomb picked up by %s",
                        pickup == -1 ? "player"
                                     : (pickup == -3 ? "a connected player" : "attacker bot"));
            }
        }
        if (m_round.bomb() != BombState::Planted) updateBombPlan(stepSeconds);
        // Post-plant: what the attacking side does once the bomb is down decides
        // whether the round is held. Measured at the moment the first defender
        // reaches the bomb, which is the decision point, not at the round end.
        if (m_round.bomb() == BombState::Planted && !m_postPlantLogged) {
            const float roundClock =
                static_cast<float>(m_round.config().roundSeconds - m_round.timeRemaining());
            if (m_postPlantClock < 0.0f) m_postPlantClock = roundClock;
            if (m_firstDefenderAtBomb < 0.0f) {
                float nearestDefender = 1.0e9f;
                for (const Bot& other : m_bots) {
                    if (!other.alive() || other.team() != RoundManager::kDefendingTeam) continue;
                    nearestDefender =
                        std::min(nearestDefender,
                                 glm::length(other.feetPosition() - m_bombPosition));
                }
                if (nearestDefender <= 3.5f) {
                    m_firstDefenderAtBomb = roundClock - m_postPlantClock;
                    SF_INFO("POSTPLANT_ARRIVE after=%.1fs nearest_defender=%.1f bomb=%.1f,%.1f,%.1f",
                            static_cast<double>(m_firstDefenderAtBomb),
                            static_cast<double>(nearestDefender), m_bombPosition.x,
                            m_bombPosition.y, m_bombPosition.z);
                }
            }
            if (m_firstDefenderAtBomb >= 0.0f) {
                int alive = 0;
                int onBomb = 0;
                int covering = 0;
                float nearest = 1.0e9f;
                float total = 0.0f;
                for (const Bot& other : m_bots) {
                    if (!other.alive() || other.team() != RoundManager::kAttackingTeam) continue;
                    ++alive;
                    const float distance = glm::length(other.feetPosition() - m_bombPosition);
                    nearest = std::min(nearest, distance);
                    total += distance;
                    if (distance <= 3.0f) {
                        ++onBomb;
                    } else if (distance <= 20.0f &&
                               m_world.lineOfSight(other.eyePosition(),
                                                   m_bombPosition + glm::vec3(0.0f, 0.12f, 0.0f))) {
                        ++covering;
                    }
                }
                SF_INFO("POSTPLANT alive=%d on_bomb=%d covering=%d nearest=%.1f mean=%.1f "
                        "defender_at_bomb=%.1fs",
                        alive, onBomb, covering, alive ? nearest : 0.0f,
                        alive ? total / static_cast<float>(alive) : 0.0f, m_firstDefenderAtBomb);
                m_postPlantLogged = true;
            }
        }
        {
            // Entry timing and togetherness: when each attacker first reached the
            // site, and how many of the side were there when the first one was.
            const glm::vec3 site = bombTargetPosition();
            if (m_attackArrivals.size() != m_bots.size()) m_attackArrivals.assign(m_bots.size(), -1.0f);
            const float roundClock =
                static_cast<float>(m_round.config().roundSeconds - m_round.timeRemaining());
            bool anyArrived = false;
            for (size_t i = 0; i < m_bots.size(); ++i) {
                if (m_attackArrivals[i] >= 0.0f) {
                    anyArrived = true;
                    continue;
                }
                if (!m_bots[i].alive() || m_bots[i].team() != RoundManager::kAttackingTeam) continue;
                if (glm::length(m_bots[i].feetPosition() - site) > 3.0f) continue;
                m_attackArrivals[i] = roundClock;
                anyArrived = true;
                SF_INFO("ATTACK_ARRIVE bot=%zu t=%.1f", i, static_cast<double>(roundClock));
            }
            if (anyArrived && !m_firstArrivalLogged) {
                m_firstArrivalLogged = true;
                int together = 0;
                for (size_t i = 0; i < m_bots.size(); ++i) {
                    if (!m_bots[i].alive() || m_bots[i].team() != RoundManager::kAttackingTeam) continue;
                    if (glm::length(m_bots[i].feetPosition() - site) <= 6.0f) ++together;
                }
                SF_INFO("ATTACK_TOGETHER attackers=%d at t=%.1f", together,
                        static_cast<double>(roundClock));
            }
        }
        for (size_t i = 0; i < m_bots.size(); ++i) {
            auto& bot = m_bots[i];
            if (!bot.alive()) continue;
            const bool attacker = bot.team() == RoundManager::kAttackingTeam;
            // Who has a job that outranks the firefight: the carrier walking to a
            // site, anyone going to a dropped bomb, a defender going to a planted
            // one.
            const bool carrier = static_cast<int>(i) == m_bombCarrier;
            const BombState bombState = m_round.bomb();
            bot.setObjectiveIsUrgent((carrier && bombState == BombState::Carried) ||
                                     (attacker && bombState == BombState::Dropped) ||
                                     (!attacker && bombState == BombState::Planted));
            if (attacker && m_round.bomb() == BombState::Planted) {
                // Hold the bomb, do not stand on it. Each attacker takes a point
                // 7-12 m off it with a line to it, so a defuser can be shot, and
                // prefers one with something between it and the way the defenders
                // come from.
                const std::vector<glm::vec3>& holds = postPlantHolds();
                if (!holds.empty()) {
                    bot.goToObjective(holds[i % holds.size()]);
                } else {
                    bot.goToObjective(m_bombPosition);
                }
            } else if ((attacker && m_round.bomb() == BombState::Dropped) ||
                (!attacker && m_round.bomb() == BombState::Planted)) bot.goToObjective(m_bombPosition);
            else if (attacker) {
                // Two bearings, both moving from the start: half the side swings
                // wide of the direct line on the way in, so the second contact
                // comes from an angle the defenders are not holding while the first
                // one is still alive. Nothing waits, because a parked element is
                // pressure the site does not feel.
                const glm::vec3 site = bombTargetPosition();
                const bool flank = (i % 2) == 1 && static_cast<int>(i) != m_bombCarrier;
                if (!flank) {
                    bot.goToObjective(site);
                } else {
                    const glm::vec3 wide = flankWaypoint(site);
                    bot.goToObjective(glm::length(bot.feetPosition() - wide) > 5.0f ? wide : site);
                }
            } else {
                // Defenders split across the two sites and rotate: the side the
                // attackers are pushing gets two of every three, the other site
                // keeps one watching.
                // Rotation by what the side actually knows, not by the plan: the
                // site an attacker was most recently seen or reported near gets
                // two of every three defenders, and with no contact at all the
                // side splits evenly instead of guessing.
                float scoreA = 1.0e9f;
                float scoreB = 1.0e9f;
                const EnemyContact* contacts =
                    m_squadIntel[RoundManager::kDefendingTeam].contacts();
                const int contactCount = m_squadIntel[RoundManager::kDefendingTeam].contactCount();
                for (int c = 0; c < contactCount; ++c) {
                    if (!contacts[c].live) continue;
                    scoreA = std::min(scoreA, glm::length(contacts[c].position - m_bombSites.siteA) +
                                                 contacts[c].age * 4.0f);
                    scoreB = std::min(scoreB, glm::length(contacts[c].position - m_bombSites.siteB) +
                                                 contacts[c].age * 4.0f);
                }
                const bool hotIsA = scoreA <= scoreB;
                const bool haveContact = std::min(scoreA, scoreB) < 1.0e8f;
                const bool holdHotSite = haveContact ? (i % 3) != 0 : (i % 2) == 0;
                const glm::vec3 hot = hotIsA ? m_bombSites.siteA : m_bombSites.siteB;
                const glm::vec3 cold = hotIsA ? m_bombSites.siteB : m_bombSites.siteA;
                // Hold the approach, not the plant spot. A defender standing on
                // the site is behind the fight by the time anyone arrives, and one
                // standing in the open lane is the first thing shot. The hold
                // point sits off the site on the side the attackers come from, and
                // the two men on a site are offset sideways so they do not stand
                // in each other's line.
                const glm::vec3 watched = holdHotSite ? hot : cold;
                glm::vec3 approach = m_spawnPoint.feetPosition - watched;
                approach.y = 0.0f;
                if (glm::length(approach) < 1.0f) approach = glm::vec3(1.0f, 0.0f, 0.0f);
                approach = glm::normalize(approach);
                const glm::vec3 sideways =
                    glm::normalize(glm::cross(approach, glm::vec3(0.0f, 1.0f, 0.0f)));
                const float lateral = (i % 2 == 0) ? 1.0f : -1.0f;
                const glm::vec3 holdPoint = m_nav.nearestWalkable(
                    watched + approach * kDefenderHoldDistance + sideways * (lateral * 3.0f));
                // A snapped hold point that lands nowhere near the site is worse
                // than standing on it.
                bot.goToObjective(glm::length(holdPoint - watched) <= 16.0f ? holdPoint : watched);
            }
            if (!attacker && m_round.bomb() == BombState::Planted &&
                glm::length(bot.feetPosition()-m_bombPosition) < 2.0f &&
                m_world.lineOfSight(bot.eyePosition(), m_bombPosition + glm::vec3(0,.12f,0))) input.defuseHeld = true;
        }
        const bool useHeld = m_playerAlive && m_window.input().keyDown(Key::E);
        if (m_round.bomb() == BombState::Carried) {
            if (m_bombCarrier == -1) input.plantHeld = useHeld && playerAtBombSite() && m_player.grounded();
            if (m_bombCarrier >= 0) {
                const auto& carrier = m_bots[static_cast<size_t>(m_bombCarrier)];
                plantFeet = carrier.feetPosition();
                input.plantHeld = carrier.alive() &&
                                  glm::length(plantFeet - bombTargetPosition()) < 2.2f;
            }
        }
        if (playerRole() == RoundManager::kDefendingTeam && useHeld && playerAtBomb())
            input.defuseHeld = true;

        // A connected player plants and defuses through the same round state the
        // host does: their use key becomes the round's plant or defuse input, and
        // the site or bomb position is theirs, not the host's.
        if (m_round.bomb() == BombState::Carried && m_bombPlayerCarrier != 0) {
            for (const RemotePlayer& remote : m_remotePlayers) {
                if (remote.id != static_cast<std::uint32_t>(m_bombPlayerCarrier)) continue;
                if (!remote.alive || !remote.useHeld) break;
                const glm::vec3 feet = remote.controller.feetPosition();
                const bool atSite = glm::length(feet - m_bombSites.siteA) <= 2.6f ||
                                    glm::length(feet - m_bombSites.siteB) <= 2.6f;
                plantFeet = feet;
                input.plantHeld = atSite && remote.controller.grounded();
                break;
            }
        }
        if (m_round.bomb() == BombState::Planted) {
            for (const RemotePlayer& remote : m_remotePlayers) {
                if (!remote.alive || remote.team != RoundManager::kDefendingTeam) continue;
                if (!remote.useHeld) continue;
                if (glm::length(remote.controller.feetPosition() - m_bombPosition) > 2.2f) continue;
                if (!m_world.lineOfSight(remote.controller.eyePosition(),
                                         m_bombPosition + glm::vec3(0.0f, 0.12f, 0.0f))) {
                    continue;
                }
                input.defuseHeld = true;
            }
        }
    }

    const BombState bombBefore = m_round.bomb();
    m_round.update(stepSeconds, input);

    if (bombBefore == BombState::Carried && m_round.bomb() == BombState::Planted) {
        m_bombPosition = plantFeet;
        const int planter = m_bombCarrier;
        const int planterPlayer = m_bombPlayerCarrier;
        m_bombPlayerCarrier = 0;
        m_bombCarrier = -2;
        m_bombPlantedThisRound = true;
        m_audio.play(SoundId::BombPlanted, 0.7f);
        m_bombBeepTimer = 0.0f;
        placeBombVisual(true);
        SF_INFO("Bomb planted by %s; %.0f s fuse",
                planterPlayer != 0 ? "a connected player"
                                   : (planter == -1 ? "player" : "attacker bot"),
                m_round.bombTimeRemaining());
    }
    if (m_bombLampEntity != kInvalidEntity) {
        const bool onTheGround = m_round.bomb() == BombState::Planted ||
                                 m_round.bomb() == BombState::Dropped;
        const float rate = m_round.bomb() == BombState::Planted ? 6.0f : 1.6f;
        m_bombLampPhase += stepSeconds * rate;
        const bool lit = onTheGround && std::fmod(m_bombLampPhase, 1.0f) < 0.5f;
        Entity& lamp = m_scene.entity(m_bombLampEntity);
        lamp.renderer.visible = lit;
        lamp.worldBoundsCenter = onTheGround ? lamp.transform.position : glm::vec3(0.0f, -200.0f, 0.0f);
    }
    if (m_round.bomb() == BombState::Planted) {
        // The beep speeds up as the fuse runs down.
        m_bombBeepTimer -= stepSeconds;
        if (m_bombBeepTimer <= 0.0f) {
            const float fuse = std::max(0.05f, m_round.bombTimeRemaining() / m_round.config().bombFuseSeconds);
            m_audio.playAt(SoundId::BombBeep, m_bombPosition, 0.7f, 0.9f + 0.6f * (1.0f - fuse));
            m_bombBeepTimer = std::max(0.12f, 1.0f * fuse);
        }
    }

    if ((m_round.phase() == RoundPhase::Ended || m_round.matchOver()) && !m_roundSettled) {
        m_roundSettled = true;
        SF_INFO("ROUND_END round=%d reason=%s winner=%d score=%d-%d planted=%d",
                m_round.roundNumber(), roundEndReasonName(m_round.lastReason()),
                static_cast<int>(m_round.lastWinner()), m_round.playerScore(),
                m_round.opponentScore(), m_bombPlantedThisRound ? 1 : 0);
        const auto awards = m_economy.settleRound(m_round.lastWinner(), m_round.lastReason(),
                                                  m_bombPlantedThisRound);
        m_playerMoney = m_economy.clampMoney(m_playerMoney + awards[playerRole()].money);
        for (std::size_t i = 0; i < m_bots.size() && i < m_botMoney.size(); ++i) {
            m_botMoney[i] = m_economy.clampMoney(m_botMoney[i] + awards[m_bots[i].team()].money);
        }
        if (m_round.lastReason() == RoundEndReason::BombDefuse) {
            m_audio.play(SoundId::BombDefused, 0.7f);
        }
        m_audio.play(m_round.lastWinner() == playerRole() ? SoundId::RoundWin : SoundId::RoundLose, 0.7f);
        SF_INFO("Round %d: %s, +$%d, wallet $%d", m_round.roundNumber(),
                roundEndReasonName(m_round.lastReason()), awards[playerRole()].money, m_playerMoney);
    }
    if (m_round.phase() == RoundPhase::Ended || m_round.phase() == RoundPhase::MatchOver) {
        if (phaseBefore != m_round.phase()) {
            SF_INFO("Round over: %s, score %d - %d", roundEndReasonName(m_round.lastReason()),
                    m_round.playerScore(), m_round.opponentScore());
        }
        placeBombVisual(false);
    }
    if (m_round.matchOver() && m_screen == Screen::Playing) {
        setScreen(Screen::MatchOver);
    }
    if (phaseBefore != RoundPhase::Halftime && m_round.phase() == RoundPhase::Halftime)
        SF_INFO("HALFTIME: %d-%d; switching sides in %.0fs",m_round.playerScore(), m_round.opponentScore(),m_round.timeRemaining());
    if (!wasSwapped && m_round.sidesSwapped()) {
        m_economy.reset(EconomyRules());
        m_playerMoney = m_economy.rules().startingMoney;
        m_playerArmour = 0;
        m_botMoney.clear();
        m_arsenal.reset(m_weaponDatabase);
        const int count = static_cast<int>(m_bots.size());
        spawnBots(count);
        SF_INFO("HALFTIME: player now defends; score preserved at %d-%d", m_round.playerScore(),m_round.opponentScore());
    }
    if (m_round.roundNumber() != roundBefore) {
        // A new round started: everyone is back on their feet.
        m_roundShotsAtStart = 0.0f;
        m_roundSettled = false;
        m_bombPlantedThisRound = false;
        m_bombPlanValid = false;
        m_bombPlanTimer = 0.0f;
        beginRoundSpawns();
        // A new round means a new buy: bots spend what they have.
        assignBotWeapons();
        m_audio.play(SoundId::RoundStart, 0.6f);
    }
}

void GameApp::sendSnapshot() {
    if (!m_isServer || m_netSession.playerCount() == 0) return;
    SnapshotMessage snapshot;
    snapshot.tick = static_cast<std::uint32_t>(m_snapshotsSent + 1);
    snapshot.roundPhase = static_cast<std::uint8_t>(m_round.phase());
    snapshot.bombState = static_cast<std::uint8_t>(m_round.bomb());
    snapshot.scoreA = static_cast<std::uint8_t>(m_round.playerScore());
    snapshot.scoreB = static_cast<std::uint8_t>(m_round.opponentScore());
    snapshot.roundTimeRemaining = m_round.timeRemaining();
    snapshot.bombTimeRemaining = m_round.bombTimeRemaining();

    auto writeActor = [](NetActor* actor, const glm::vec3& feet, float yaw, float pitch,
                         float health, int team, bool alive, bool isPlayer) {
        actor->x = feet.x;
        actor->y = feet.y;
        actor->z = feet.z;
        actor->yaw = yaw;
        actor->pitch = pitch;
        actor->health = health;
        actor->team = static_cast<std::uint8_t>(team);
        actor->alive = alive ? 1 : 0;
        actor->isPlayer = isPlayer ? 1 : 0;
    };

    snapshot.actorCount = 0;
    writeActor(&snapshot.actors[snapshot.actorCount], m_player.feetPosition(), m_player.yaw(),
               m_player.pitch(), m_playerHealth, playerRole(), m_playerAlive, true);
    snapshot.actors[snapshot.actorCount].id = 0;
    snapshot.actors[snapshot.actorCount].ammo =
        static_cast<std::uint8_t>(std::clamp(m_arsenal.magazineAmmo(), 0, 255));
    ++snapshot.actorCount;
    for (const RemotePlayer& remote : m_remotePlayers) {
        if (snapshot.actorCount >= kMaxNetActors) break;
        writeActor(&snapshot.actors[snapshot.actorCount], remote.controller.feetPosition(),
                   remote.controller.yaw(), remote.controller.pitch(), remote.health, remote.team,
                   remote.alive, true);
        snapshot.actors[snapshot.actorCount].id = static_cast<std::uint8_t>(remote.id);
        snapshot.actors[snapshot.actorCount].ammo =
            static_cast<std::uint8_t>(std::clamp(remote.arsenal.magazineAmmo(), 0, 255));
        ++snapshot.actorCount;
    }
    for (size_t i = 0; i < m_bots.size() && snapshot.actorCount < kMaxNetActors; ++i) {
        writeActor(&snapshot.actors[snapshot.actorCount], m_bots[i].feetPosition(),
                   m_bots[i].yawDegrees(), m_bots[i].pitchDegrees(), m_bots[i].health(),
                   m_bots[i].team(), m_bots[i].alive(), false);
        snapshot.actors[snapshot.actorCount].id = 0;
        snapshot.actors[snapshot.actorCount].ammo =
            static_cast<std::uint8_t>(std::clamp(m_bots[i].magazineAmmo(), 0, 255));
        ++snapshot.actorCount;
    }

    for (const NetPlayerState& player : m_netSession.players()) {
        SnapshotMessage perClient = snapshot;
        perClient.yourId = player.id;
        perClient.ackSequence = player.acknowledgedSequence;
        if (m_options.netDebug && (m_snapshotsSent % 20) == 0) {
            SF_INFO("NETDBG sent yourId=%u ack=%u seq=%u sizeof=%zu", perClient.yourId,
                    perClient.ackSequence, player.lastSequence, sizeof(SnapshotMessage));
        }
        if (m_net.sendTo(player.host, player.port, &perClient, sizeof(perClient))) ++m_snapshotsSent;
    }
}

void GameApp::applySnapshot(const SnapshotMessage& snapshot) {
    ++m_snapshotsReceived;
    if (snapshot.actorCount == 0) return;

    // The server says which body in this snapshot is ours. Before the welcome
    // arrives the host's body is the only human in the list, so fall back to it.
    const NetActor* mine = nullptr;
    for (int i = 0; i < snapshot.actorCount; ++i) {
        const NetActor& actor = snapshot.actors[i];
        if (actor.isPlayer == 0) continue;
        if (actor.id == snapshot.yourId) { mine = &actor; break; }
        if (mine == nullptr) mine = &actor;
    }
    if (mine != nullptr) {
        // Position is reconciled, not copied: reconcileLocalPlayer has already put
        // this body where the server says plus our own unacknowledged input.
        m_playerHealth = mine->health;
        m_playerAlive = mine->alive != 0;
        // Ammunition is the server's to count, so the HUD shows its number and
        // not one this machine invented.
        m_arsenal.setMagazine(m_arsenal.current().id, static_cast<int>(mine->ammo));
    }

    // Every other human body in the snapshot gets a body of its own here, keyed
    // by the id the server gave it, so two clients see each other move.
    for (int i = 0; i < snapshot.actorCount; ++i) {
        const NetActor& actor = snapshot.actors[i];
        if (actor.isPlayer == 0) continue;
        if (mine != nullptr && &actor == mine) continue;
        RemotePlayer* remote = nullptr;
        for (RemotePlayer& candidate : m_remotePlayers) {
            if (candidate.id == actor.id) { remote = &candidate; break; }
        }
        if (remote == nullptr) {
            RemotePlayer fresh;
            fresh.id = actor.id;
            fresh.controller.configure(PlayerConfig());
            char prefix[32];
            std::snprintf(prefix, sizeof(prefix), "remote-%u", actor.id);
            CharacterModel::build(m_scene, m_characterMeshes, m_uniforms[1], m_uniforms[2],
                                  prefix, &fresh.rig);
            m_remotePlayers.push_back(fresh);
            remote = &m_remotePlayers.back();
        }
        remote->controller.teleport(glm::vec3(actor.x, actor.y, actor.z), actor.yaw, actor.pitch);
        remote->yaw = actor.yaw;
        remote->pitch = actor.pitch;
        remote->health = actor.health;
        remote->team = actor.team;
        remote->alive = actor.alive != 0;
        remote->inSnapshot = true;
    }

    // Bots travel in the same list, in the order the server keeps them.
    size_t botIndex = 0;
    for (int i = 0; i < snapshot.actorCount && botIndex < m_bots.size(); ++i) {
        const NetActor& actor = snapshot.actors[i];
        if (actor.isPlayer != 0) continue;
        m_bots[botIndex].spawn(glm::vec3(actor.x, actor.y, actor.z), actor.yaw);
        if (actor.alive == 0) m_bots[botIndex].applyDamage(1000.0f);
        m_botLastFeet[botIndex] = glm::vec3(actor.x, actor.y, actor.z);
        ++botIndex;
    }
    syncBotEntities();
}

void GameApp::dropRemotePlayer(std::uint32_t id) {
    m_netSession.remove(id);
    for (size_t i = 0; i < m_remotePlayers.size(); ++i) {
        if (m_remotePlayers[i].id != id) continue;
        // Take the body out of the scene, otherwise a departed player's figure
        // keeps standing where they logged out.
        const CharacterRig& rig = m_remotePlayers[i].rig;
        const EntityId parts[] = {rig.head,   rig.torso,        rig.hips,
                                  rig.upperArmLeft, rig.upperArmRight, rig.foreArmLeft,
                                  rig.foreArmRight, rig.thighLeft,    rig.thighRight,
                                  rig.shinLeft,     rig.shinRight};
        for (EntityId part : parts) {
            if (part != kInvalidEntity && m_scene.valid(part)) m_scene.entity(part).hasMesh = false;
        }
        m_remotePlayers.erase(m_remotePlayers.begin() + static_cast<long>(i));
        return;
    }
}

void GameApp::updateRemotePlayers(double stepSeconds) {
    const float step = static_cast<float>(stepSeconds);
    for (RemotePlayer& remote : m_remotePlayers) {
        if (!remote.alive) continue;
        remote.controller.setViewAngles(remote.yaw, remote.pitch);
        // The controller resolves its own collisions through the world it was
        // given. Teleporting the result back each frame would zero the velocity
        // and the player would never get going.
        remote.controller.update(remote.input, step);
        const glm::vec3 feet = remote.controller.feetPosition();
        const glm::vec3 velocity = remote.controller.velocity();
        remote.horizontalSpeed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
        remote.walkPhase += remote.horizontalSpeed * step;
        if (m_options.netDebug) {
            SF_INFO("NETDBG player %u wish %.2f,%.2f vel %.2f alive %d pos %.2f,%.2f,%.2f", remote.id,
                    remote.input.wishDirection.x, remote.input.wishDirection.z,
                    remote.horizontalSpeed, remote.alive ? 1 : 0, feet.x, feet.y, feet.z);
        }
    }
    updateRemoteCombat(stepSeconds);
}

void GameApp::updateRemoteCombat(double stepSeconds) {
    const float step = static_cast<float>(stepSeconds);
    const bool roundLive = m_round.phase() == RoundPhase::Live;
    for (RemotePlayer& remote : m_remotePlayers) {
        remote.arsenal.update(step);
        const bool pressed = remote.triggerHeld && !remote.triggerWasHeld;
        remote.triggerWasHeld = remote.triggerHeld;
        if (!remote.alive || !roundLive) continue;

        // Every body this player can hit, described the way the host's shots
        // describe them, so a networked player deals exactly the damage a bot at
        // the same range would. The muzzle sits inside the shooter's own
        // capsule, so his own body is not in the list.
        std::vector<HitTarget> bodies;
        bodies.reserve(m_remotePlayers.size() + m_bots.size() + 1);
        if (m_playerAlive) {
            bodies.push_back(HitTarget::humanoid(kPlayerHitHandle, playerRole(), true,
                                                 m_player.feetPosition(),
                                                 m_player.capsule().radius,
                                                 m_player.capsule().height));
        }
        for (const RemotePlayer& other : m_remotePlayers) {
            if (other.id == remote.id || !other.alive) continue;
            bodies.push_back(HitTarget::humanoid(
                kRemoteHitHandleBase + static_cast<int>(other.id), other.team, true,
                other.controller.feetPosition(), other.controller.capsule().radius,
                other.controller.capsule().height));
        }
        for (size_t i = 0; i < m_bots.size(); ++i) {
            if (!m_bots[i].alive()) continue;
            bodies.push_back(HitTarget::humanoid(static_cast<int>(i), m_bots[i].team(), true,
                                                 m_bots[i].feetPosition(),
                                                 m_bots[i].config().bodyRadius,
                                                 m_bots[i].config().bodyHeight));
        }

        ShotRequest shot;
        bool dryFire = false;
        if (!remote.arsenal.updateTrigger(remote.triggerHeld, pressed, remote.horizontalSpeed,
                                          &shot, &dryFire)) {
            continue;
        }
        if (m_options.netDebug) {
            SF_INFO("NETDBG player %u fired %s ammo %d bodies %zu", remote.id,
                    remote.arsenal.current().id.c_str(), remote.arsenal.magazineAmmo(),
                    bodies.size());
        }

        const glm::vec3 origin = remote.controller.eyePosition();
        const glm::vec3 direction = viewForward(remote.yaw, remote.pitch);
        const ShotOutcome outcome = m_combat.resolveShot(shot, origin, direction, m_world, nullptr,
                                                         bodies, remote.team, false);
        for (const TargetHit& hit : outcome.targetHits) {
            if (hit.handle == kPlayerHitHandle) {
                damagePlayer(hit.damage, origin);
                continue;
            }
            if (hit.handle >= kRemoteHitHandleBase) {
                const std::uint32_t targetId =
                    static_cast<std::uint32_t>(hit.handle - kRemoteHitHandleBase);
                for (RemotePlayer& other : m_remotePlayers) {
                    if (other.id != targetId || !other.alive) continue;
                    other.health -= hit.damage;
                    if (other.health <= 0.0f) {
                        other.health = 0.0f;
                        other.alive = false;
                        other.input = PlayerInputState();
                        other.useHeld = false;
                        SF_INFO("Network: player %u killed player %u", remote.id, other.id);
                    }
                    break;
                }
                continue;
            }
            if (hit.handle < 0 || static_cast<size_t>(hit.handle) >= m_bots.size()) continue;
            Bot& bot = m_bots[static_cast<size_t>(hit.handle)];
            if (!bot.alive()) continue;
            if (bot.applyDamage(hit.damage)) {
                SF_INFO("Network: player %u killed bot %d", remote.id, hit.handle);
                if (!bot.weaponId().empty()) {
                    dropWeapon(bot.weaponId(), bot.feetPosition(), bot.magazineAmmo());
                }
            }
        }
        if (m_showDebugOverlay) {
            m_lines.addLine(origin, outcome.impactPoint, glm::vec4(1.0f, 0.62f, 0.30f, 0.5f));
        }
    }
}

void GameApp::predictLocalFrame(float deltaSeconds) {
    if (!m_isClient || !m_playerAlive || deltaSeconds <= 0.0f) return;
    PendingInput pending;
    pending.sequence = m_clientFrameSequence;
    pending.input = m_clientFrameInput;
    pending.dt = deltaSeconds;
    m_pendingInputs.push_back(pending);
    // Nothing the server will not acknowledge for a while; a long silence must not
    // grow this without bound.
    if (m_pendingInputs.size() > 240) m_pendingInputs.erase(m_pendingInputs.begin());

    const glm::vec3 before = m_player.feetPosition();
    m_player.update(m_clientFrameInput, deltaSeconds);
    m_predictedTravel += glm::length(m_player.feetPosition() - before);
}

void GameApp::watchNearestPlayer() {
    if (m_remotePlayers.empty()) return;

    if (!m_netWatchPlaced) {
        // Place the camera once, six metres off the body on the side this client
        // already stands on, and keep it there. A body walking across a still
        // frame is what shows interpolation on screen; a camera that follows it
        // would keep it in the same place in every shot.
        // Where the snapshot history puts the body, not where it was last drawn:
        // on the first frame with a body in it, it has not been drawn yet.
        const float placeTime =
            static_cast<float>(nowSeconds()) - SnapshotBuffer::kInterpolationDelay;
        glm::vec3 best(0.0f);
        float bestDistance = 1e9f;
        for (const RemotePlayer& remote : m_remotePlayers) {
            glm::vec3 at = remote.lastDrawnFeet;
            glm::vec3 sampled(0.0f);
            float sampledYaw = 0.0f;
            float sampledPitch = 0.0f;
            if (m_snapshots.sampleActorById(static_cast<std::uint8_t>(remote.id), placeTime, &sampled,
                                            &sampledYaw, &sampledPitch)) {
                at = sampled;
            }
            const float distance = glm::length(at - m_player.feetPosition());
            if (distance < bestDistance) {
                bestDistance = distance;
                best = at;
            }
        }
        glm::vec3 away = m_player.feetPosition() - best;
        away.y = 0.0f;
        if (glm::length(away) < 0.5f) away = glm::vec3(1.0f, 0.0f, 0.0f);
        away = glm::normalize(away);
        m_netWatchEye = m_nav.nearestWalkable(best + away * 6.0f);
        const glm::vec3 target = best + glm::vec3(0.0f, 1.05f, 0.0f);
        const glm::vec3 delta = target - (m_netWatchEye + glm::vec3(0.0f, 1.62f, 0.0f));
        const float flat = std::sqrt(delta.x * delta.x + delta.z * delta.z);
        m_netWatchYaw = degreesf(std::atan2(delta.z, delta.x));
        m_netWatchPitch = degreesf(std::atan2(delta.y, flat));
        m_netWatchPlaced = true;
        SF_INFO("NETWATCH camera at %.2f,%.2f,%.2f yaw %.0f pitch %.0f, watching from %.2f m",
                m_netWatchEye.x, m_netWatchEye.y, m_netWatchEye.z, m_netWatchYaw, m_netWatchPitch,
                glm::length(best - m_netWatchEye));
    }

    // The server's snapshots put this client's own body back where the server says
    // it is, every snapshot, so the camera is re-placed every frame instead.
    m_player.teleport(m_netWatchEye, m_netWatchYaw, m_netWatchPitch);
    m_previousEyePosition = m_player.eyePosition();
    m_previousYawDegrees = m_player.yaw();
    m_previousPitchDegrees = m_player.pitch();
}

void GameApp::syncRemotePlayerEntities() {
    const float renderTime = static_cast<float>(nowSeconds()) - SnapshotBuffer::kInterpolationDelay;
    for (RemotePlayer& remote : m_remotePlayers) {
        glm::vec3 feet = remote.controller.feetPosition();
        float yaw = remote.controller.yaw();
        float pitch = remote.controller.pitch();
        if (m_isClient) {
            // Another machine's body is drawn between the two snapshots that
            // bracket the render time, so it walks instead of stepping 20 times
            // a second. With no history yet, its last known pose stands.
            glm::vec3 sampledFeet(0.0f);
            float sampledYaw = 0.0f;
            float sampledPitch = 0.0f;
            if (m_snapshots.sampleActorById(static_cast<std::uint8_t>(remote.id), renderTime,
                                            &sampledFeet, &sampledYaw, &sampledPitch)) {
                feet = sampledFeet;
                yaw = sampledYaw;
                pitch = sampledPitch;
            }
        }
        remote.walkPhase += glm::length(feet - remote.lastDrawnFeet);
        remote.lastDrawnFeet = feet;
        CharacterModel::pose(m_scene, remote.rig, feet, yaw, remote.walkPhase,
                             remote.alive ? 0.0f : 1.0f);
    }
}

void GameApp::reconcileLocalPlayer(const SnapshotMessage& snapshot) {
    for (int i = 0; i < static_cast<int>(snapshot.actorCount); ++i) {
        const NetActor& actor = snapshot.actors[i];
        if (actor.id != snapshot.yourId || actor.isPlayer == 0) continue;
        const glm::vec3 authoritative(actor.x, actor.y, actor.z);
        const glm::vec3 predicted = m_player.feetPosition();

        // Everything the server has applied is settled; everything after it is
        // still ours to replay.
        while (!m_pendingInputs.empty() &&
               m_pendingInputs.front().sequence <= snapshot.ackSequence) {
            m_pendingInputs.erase(m_pendingInputs.begin());
        }

        // The view is this machine's to own: the server's yaw and pitch are what
        // we sent it, so taking them back would fight the mouse.
        m_player.teleport(authoritative, m_player.yaw(), m_player.pitch());
        for (const PendingInput& pending : m_pendingInputs) {
            m_player.update(pending.input, pending.dt);
        }

        const float error = glm::length(m_player.feetPosition() - predicted);
        if (!m_clientPlaced) {
            // The first snapshot puts this body where the server spawned it. That
            // is a placement, not a drift, so it is reported on its own.
            m_clientPlaced = true;
            m_firstPlacementGap = error;
            return;
        }
        m_maxReplayError = std::max(m_maxReplayError, error);
        if (error > kReconcileSnapDistance) ++m_clientSnaps;
        return;
    }
}

void GameApp::updateNetworking(double frameDelta) {
    if (!m_net.isOpen()) return;
    char buffer[1024];
    std::string fromHost;
    unsigned short fromPort = 0;
    int received = 0;
    while ((received = m_net.receiveFrom(buffer, sizeof(buffer), &fromHost, &fromPort)) > 0) {
        const auto* header = reinterpret_cast<const NetMessageHeader*>(buffer);
        if (header->type == static_cast<std::uint8_t>(NetMessageType::Hello) &&
            messageLooksValid<HelloMessage>(buffer, received) && m_isServer) {
            const std::uint32_t id =
                m_netSession.accept(fromHost, fromPort, RoundManager::kDefendingTeam,
                                    m_nav.nearestWalkable(m_bombSites.siteB));
            WelcomeMessage welcome;
            welcome.playerIndex = id;
            if (id != 0) {
                RemotePlayer remote;
                remote.id = id;
                remote.spawnFeet = m_nav.nearestWalkable(m_bombSites.siteB);
                remote.controller.configure(PlayerConfig());
                remote.controller.teleport(remote.spawnFeet, 90.0f, 0.0f);
                remote.arsenal.reset(m_weaponDatabase);
                remote.arsenal.equipById("rifle");
                remote.controller.setWorld(&m_world);
                remote.health = 100.0f;
                remote.alive = true;
                char prefix[32];
                std::snprintf(prefix, sizeof(prefix), "remote-%u", id);
                CharacterModel::build(m_scene, m_characterMeshes, m_uniforms[1], m_uniforms[2],
                                      prefix, &remote.rig);
                m_remotePlayers.push_back(remote);
                SF_INFO("Network: player %u joined from %s:%u", id, fromHost.c_str(), fromPort);
            } else {
                SF_INFO("Network: refused a connection from %s:%u, the server is full",
                        fromHost.c_str(), fromPort);
            }
            m_net.sendTo(fromHost, fromPort, &welcome, sizeof(welcome));
        } else if (header->type == static_cast<std::uint8_t>(NetMessageType::Input) &&
                   messageLooksValid<InputMessage>(buffer, received) && m_isServer) {
            ++m_inputsReceived;
            std::uint32_t sender = 0;
            for (const NetPlayerState& player : m_netSession.players()) {
                if (player.host == fromHost && player.port == fromPort) sender = player.id;
            }
            const InputMessage& message = *reinterpret_cast<const InputMessage*>(buffer);
            std::string error;
            if (sender != 0 && m_netSession.receiveInput(sender, message, &error)) {
                for (RemotePlayer& remote : m_remotePlayers) {
                    if (remote.id != sender) continue;
                    const float yawRadians = radiansf(message.yaw);
                    const glm::vec3 forward(std::cos(yawRadians), 0.0f, std::sin(yawRadians));
                    const glm::vec3 right(-std::sin(yawRadians), 0.0f, std::cos(yawRadians));
                    glm::vec3 wish = forward * message.moveZ + right * message.moveX;
                    const float length = glm::length(wish);
                    if (length > 1.0f) wish /= length;
                    remote.yaw = message.yaw;
                    remote.pitch = message.pitch;
                    remote.input.wishDirection = wish;
                    remote.input.jump = message.jump != 0;
                    remote.input.crouch = message.crouch != 0;
                    remote.input.sprint = message.sprint != 0;
                    remote.triggerHeld = message.firing != 0;
                    remote.useHeld = message.use != 0;
                    if (message.grenade != 0 && remote.alive &&
                        m_round.phase() == RoundPhase::Live) {
                        // The throw comes from this player's hand along this
                        // player's view, not from the host's.
                        const GrenadeKind kind = message.grenade == 2 ? GrenadeKind::Flash
                                                                     : GrenadeKind::Smoke;
                        int& carried = kind == GrenadeKind::Smoke ? remote.smokeGrenades
                                                                  : remote.flashGrenades;
                        const glm::vec3 forward = viewForward(remote.yaw, remote.pitch);
                        const glm::vec3 origin = remote.controller.eyePosition() + forward * 0.45f;
                        const glm::vec3 direction = forward + glm::vec3(0.0f, 0.10f, 0.0f);
                        if (carried > 0 &&
                            m_grenades.throwGrenade(kind, origin, direction, remote.team, true)) {
                            --carried;
                            SF_INFO("Network: player %u threw a %s (%d left)", remote.id,
                                    grenadeKindName(kind), carried);
                        }
                    }
                    if (message.reload != 0) remote.arsenal.startReload();
                    if (message.switchWeapon != 0) {
                        static const char* kSlots[] = {"pistol",  "rifle",        "smg", "shotgun",
                                                       "sniper", "machinegun", "knife"};
                        if (message.switchWeapon >= 1 && message.switchWeapon <= 7) {
                            remote.arsenal.equipById(kSlots[message.switchWeapon - 1]);
                        } else if (message.switchWeapon == 200) {
                            remote.arsenal.cycleWeapon(1);
                        } else if (message.switchWeapon == 199) {
                            remote.arsenal.cycleWeapon(-1);
                        }
                    }
                }
            } else if (sender != 0) {
                SF_INFO("Network: refused input from player %u (%s)", sender, error.c_str());
            }
        } else if (header->type == static_cast<std::uint8_t>(NetMessageType::Snapshot) &&
                   messageLooksValid<SnapshotMessage>(buffer, received) && m_isClient) {
            const SnapshotMessage& snapshot = *reinterpret_cast<const SnapshotMessage*>(buffer);
            m_snapshots.push(snapshot, static_cast<float>(nowSeconds()));
            reconcileLocalPlayer(snapshot);
            applySnapshot(snapshot);
        } else if (header->type == static_cast<std::uint8_t>(NetMessageType::Bye) &&
                   received >= static_cast<int>(sizeof(NetMessageHeader)) && m_isServer) {
            for (const NetPlayerState& player : m_netSession.players()) {
                if (player.host != fromHost || player.port != fromPort) continue;
                SF_INFO("Network: player %u left", player.id);
                dropRemotePlayer(player.id);
                break;
            }
        } else if (header->type == static_cast<std::uint8_t>(NetMessageType::Welcome) &&
                   messageLooksValid<WelcomeMessage>(buffer, received)) {
            m_localPlayerId = reinterpret_cast<const WelcomeMessage*>(buffer)->playerIndex;
            SF_INFO("Network: joined the server as player %u", m_localPlayerId);
        }
    }

    if (m_isServer) {
        m_netSession.tick(static_cast<float>(frameDelta));
        // A client that went quiet loses its slot; its body goes with it.
        for (size_t i = m_remotePlayers.size(); i-- > 0;) {
            if (m_netSession.find(m_remotePlayers[i].id) == nullptr) {
                SF_INFO("Network: player %u timed out", m_remotePlayers[i].id);
                dropRemotePlayer(m_remotePlayers[i].id);
            }
        }
        // 20 snapshots a second is plenty at these speeds and keeps the packet
        // rate small on a LAN.
        m_snapshotTimer += static_cast<float>(frameDelta);
        if (m_snapshotTimer >= 0.05f) {
            m_snapshotTimer = 0.0f;
            sendSnapshot();
        }
    } else if (m_isClient) {
        InputMessage input;
        input.sequence = ++m_inputSequence;
        input.yaw = m_player.yaw();
        input.pitch = m_player.pitch();
        const Input& keys = m_window.input();
        input.moveZ = (keys.keyDown(Key::W) ? 1.0f : 0.0f) - (keys.keyDown(Key::S) ? 1.0f : 0.0f);
        input.moveX = (keys.keyDown(Key::D) ? 1.0f : 0.0f) - (keys.keyDown(Key::A) ? 1.0f : 0.0f);
        input.jump = m_playerInput.jump ? 1 : 0;
        input.crouch = m_playerInput.crouch ? 1 : 0;
        input.sprint = m_playerInput.sprint ? 1 : 0;
        input.firing = (keys.mouseDown(0) && m_cursorCaptured && m_playerAlive) ? 1 : 0;
        input.reload = keys.keyPressed(Key::R) ? 1 : 0;
        static const Key kSlotKeys[] = {Key::Digit1, Key::Digit2, Key::Digit3, Key::Digit4,
                                        Key::Digit5, Key::Digit6, Key::Digit7};
        for (int slot = 0; slot < 7; ++slot) {
            if (keys.keyPressed(kSlotKeys[slot])) {
                input.switchWeapon = static_cast<std::uint8_t>(slot + 1);
            }
        }
        if (keys.keyPressed(Key::Q)) input.switchWeapon = 199;
        if (keys.keyPressed(Key::F)) input.grenade = 1;
        if (keys.keyPressed(Key::V)) input.grenade = 2;
        m_net.sendTo(m_connectHost, m_connectPort, &input, sizeof(input));

        // The same wish the server will build from this packet, so this machine
        // can move its own body now instead of waiting for the round trip.
        const float yawRadians = radiansf(input.yaw);
        const glm::vec3 forward(std::cos(yawRadians), 0.0f, std::sin(yawRadians));
        const glm::vec3 right(-std::sin(yawRadians), 0.0f, std::cos(yawRadians));
        glm::vec3 wish = forward * input.moveZ + right * input.moveX;
        if (glm::length(wish) > 1.0f) wish = glm::normalize(wish);
        m_clientFrameInput.wishDirection = wish;
        m_clientFrameInput.jump = input.jump != 0;
        m_clientFrameInput.crouch = input.crouch != 0;
        m_clientFrameInput.sprint = input.sprint != 0;
        m_clientFrameSequence = input.sequence;
    }
}

int GameApp::runKeyChecks() {
    // The acceptance checklist the user cannot run for us: every key the HUD
    // and START-HERE name, pressed for real, with the effect checked.
    int failures = 0;
    auto report = [&failures](const char* what, bool ok) {
        SF_INFO("CHECK %s: %s", ok ? "PASS" : "FAIL", what);
        if (!ok) ++failures;
    };
    // The keys are gameplay keys, so the checklist runs in play, not in a menu.
    setScreen(Screen::Playing);
    auto press = [this](Key key) {
        Input& input = m_window.input();
        input.injectKey(key, true);
        processInput(1.0f / 60.0f);
        simulate(1.0f / 120.0f);
        input.injectKey(key, false);
        processInput(1.0f / 60.0f);
        simulate(1.0f / 120.0f);
    };

    // Weapon keys.
    const char* weaponKeys[7] = {"pistol", "rifle", "smg", "shotgun", "sniper", "machinegun", "knife"};
    for (int i = 0; i < 7; ++i) {
        const Key key = static_cast<Key>(static_cast<int>(Key::Digit1) + i);
        press(key);
        char what[96];
        std::snprintf(what, sizeof(what), "key %d equips %s", i + 1, weaponKeys[i]);
        report(what, m_arsenal.current().id == weaponKeys[i]);
    }

    // Q and E cycle.
    const std::string before = m_arsenal.current().id;
    press(Key::E);
    const std::string afterE = m_arsenal.current().id;
    press(Key::Q);
    const std::string afterQ = m_arsenal.current().id;
    report("E cycles to another weapon", afterE != before);
    report("Q cycles back", afterQ == before);

    // Reload.
    press(Key::Digit2);
    m_arsenal.update(0.5f);   // finish the weapon switch
    ShotRequest reloadShot;
    m_arsenal.updateTrigger(true, true, 0.0f, &reloadShot);
    const int ammoBefore = m_arsenal.magazineAmmo();
    press(Key::R);
    report("R starts a reload after firing", reloadShot.fired && m_arsenal.reloading());

    // Quality presets.
    press(Key::F1);
    report("F1 selects LOW", m_renderer.preset().name == "LOW");
    press(Key::F2);
    report("F2 selects MEDIUM", m_renderer.preset().name == "MEDIUM");
    press(Key::F3);
    report("F3 selects HIGH", m_renderer.preset().name == "HIGH");

    // Debug overlay.
    const bool overlayBefore = m_showDebugOverlay;
    press(Key::F4);
    report("F4 toggles the debug HUD", m_showDebugOverlay != overlayBefore);
    press(Key::F4);
    report("F4 toggles it back", m_showDebugOverlay == overlayBefore);

    // Buy menu opens and closes during the buy phase.
    m_buyMenuOpen = false;
    press(Key::B);
    const bool opened = m_buyMenuOpen;
    press(Key::B);
    report("B opens the buy menu in the buy phase", opened);
    report("B closes it again", !m_buyMenuOpen);

    // Buying: a rifle is unaffordable at the starting wallet, then affordable.
    m_playerMoney = 100;
    const std::string walletBefore = m_arsenal.current().id;
    press(Key::Digit2);
    report("an unaffordable weapon is refused and costs nothing", m_playerMoney == 100 &&
                                                                     m_arsenal.current().id == walletBefore);
    m_playerMoney = 3000;
    press(Key::Digit2);
    report("an affordable weapon is bought and equipped", m_arsenal.current().id == "rifle" &&
                                                              m_playerMoney == 3000 - 2700);

    // Screenshot key writes a file.
    press(Key::F12);
    report("F12 writes a screenshot", m_captureIndex > 0);

    // Camera: a known mouse movement must turn the view by pixels times the
    // sensitivity setting, in the direction a hand expects (mouse down looks
    // down), and the first movement after a capture must not jump.
    {
        setScreen(Screen::Playing);
        m_cursorCaptured = true;   // the look path only reads the mouse when captured
        m_player.setViewAngles(0.0f, 0.0f);
        m_previousYawDegrees = 0.0f;
        m_previousPitchDegrees = 0.0f;
        m_window.input().resetMouseTracking();
        m_window.input().onMouseMove(640.0, 360.0);   // baseline, must not move
        processInput(1.0f / 60.0f);
        simulate(1.0f / 120.0f);
        report("the first mouse position after capture is a baseline", std::fabs(m_player.pitch()) < 0.01f);

        m_window.input().onMouseMove(740.0, 420.0);   // 100 right, 60 down
        processInput(1.0f / 60.0f);
        simulate(1.0f / 120.0f);
        const float expectedYaw = 100.0f * m_sensitivity;
        const float expectedPitch = -60.0f * m_sensitivity;
        report("moving the mouse right turns the view right",
               std::fabs(m_player.yaw() - expectedYaw) < 0.5f);
        report("moving the mouse down looks down, by pixels times sensitivity",
               std::fabs(m_player.pitch() - expectedPitch) < 0.5f);
        m_window.input().resetMouseTracking();
        m_player.setViewAngles(0.0f, 0.0f);
    }

    // Audio: a sound that loads but decodes to silence is worse than a missing
    // one, because everything reports success.
    {
        const float riflePeak = m_audio.peakLevel(SoundId::RifleShot);
        const float footstepPeak = m_audio.peakLevel(SoundId::Footstep);
        report("the rifle shot carries real audio, not silence", riflePeak > 0.5f);
        report("the footstep carries real audio, not silence", footstepPeak > 0.5f);
        for (const SoundId sound : {SoundId::PistolShot, SoundId::SmgShot, SoundId::ShotgunShot,
                                    SoundId::SniperShot, SoundId::MachineGunShot,
                                    SoundId::KnifeSwing, SoundId::Jump}) {
            report("recorded effect decodes above the silence floor", m_audio.peakLevel(sound) > 0.30f);
        }
        SF_INFO("Audio levels: rifle peak %.2f, footstep peak %.2f, master volume %.2f", riflePeak,
                footstepPeak, m_volume);
    }

    // Tracers: the line batch must be empty at the start of every frame, or
    // every tracer ever fired stays on screen.
    {
        if (kCombatEnabled) {
            m_lines.beginFrame();
            m_lines.addLine(glm::vec3(0.0f), glm::vec3(1.0f), glm::vec4(1.0f));
            const size_t afterAdd = m_lines.lineCount();
            m_lines.beginFrame();
            report("tracers are cleared every frame",
                   afterAdd == 1 && m_lines.lineCount() == 0);
        }
    }

    // Menus: every screen opens, adjusts and closes, and Play starts a match.
    setScreen(Screen::MainMenu);
    report("the game opens on the main menu", m_screen == Screen::MainMenu);
    m_menuIndex = 1;
    activateMenuItem(1);
    report("settings opens from the main menu", m_screen == Screen::Settings);
    const float sensitivityBefore = m_sensitivity;
    adjustMenuItem(0, 1);
    report("settings adjust the sensitivity", m_sensitivity > sensitivityBefore);
    const float volumeBefore = m_volume;
    adjustMenuItem(2, -1);
    report("settings adjust the volume", m_volume < volumeBefore);
    const std::string presetBefore = m_renderer.preset().name;
    adjustMenuItem(3, 1);
    report("settings change the quality preset", m_renderer.preset().name != presetBefore);
    // Put the preset and the wallet back so a check run does not leave the
    // machine on a different preset than the one it ships with.
    if (const QualityPreset* preset = qualityPresetByName(presetBefore)) {
        std::string presetError;
        adoptPreset(*preset);
    }
    activateMenuItem(menuItemCount() - 1);
    report("settings go back to the main menu", m_screen == Screen::MainMenu);
    m_menuIndex = 2;
    activateMenuItem(2);
    report("controls opens", m_screen == Screen::Controls);
    activateMenuItem(0);
    report("controls goes back", m_screen == Screen::MainMenu);
    m_menuIndex = 0;
    activateMenuItem(0);
    report("play starts a match", m_screen == Screen::Playing && m_round.roundNumber() == 1);
    setScreen(Screen::Paused);
    report("escape pauses", m_screen == Screen::Paused);
    m_menuIndex = 0;
    activateMenuItem(0);
    report("resume returns to play", m_screen == Screen::Playing);

    SF_INFO("KEY_CHECKS_DONE failures=%d", failures);
    return failures;
}

bool GameApp::captureScreenshot(const std::string& name) {
    char filename[256];
    std::snprintf(filename, sizeof(filename), "%s-%03d.png", name.c_str(), m_captureIndex++);
    const std::string directory =
        m_options.screenshotDirectory.empty() ? fsutil::executableDirectory()
                                              : m_options.screenshotDirectory;
    if (!directory.empty()) fsutil::ensureDirectory(directory);
    const std::string path = fsutil::joinPath(directory, filename);
    if (!m_window.saveScreenshot(path)) {
        SF_ERROR("Could not write the screenshot %s", path.c_str());
        return false;
    }
    SF_INFO("Screenshot written: %s", path.c_str());
    return true;
}

bool GameApp::executeConsoleCommand(const std::string& command, const std::string& arguments,
                                    std::string* output) {
    auto setOutput = [output](const std::string& text) {
        if (output) *output = text;
    };

    if (command == "help") {
        setOutput(std::string(SF_VERSION_DISPLAY) +
                  " - commands: help, preset <low|medium|high>, vsync <on|off>, "
                  "sensitivity <0.05-2.0 deg/px>, fov <60-110>, settings, stats, pos, screenshot, "
                  "quit");
        return true;
    }
    if (command == "preset") {
        const QualityPreset* preset = qualityPresetByName(arguments);
        if (!preset) {
            setOutput("unknown preset; available: " + qualityPresetNames());
            return true;
        }
        std::string error;
        adoptPreset(*preset);
        saveSettings();
        return true;
    }
    if (command == "bots") {
        const int count = std::atoi(arguments.c_str());
        if (count < 0 || count > kMaxMatchBots) {
            setOutput("bots <0-9>");
            return true;
        }
        if (!m_nav.valid()) {
            setOutput("bots: no navigation mesh");
            return true;
        }
        if (m_round.phase() == RoundPhase::Live) {
            setOutput("Bot count can only change between live rounds");
            return true;
        }
        spawnBots(count);
        beginRoundSpawns();
        char buffer[96];
        std::snprintf(buffer, sizeof(buffer), "bots %d", count);
        setOutput(buffer);
        return true;
    }
    if (command == "volume") {
        const float value = static_cast<float>(std::atof(arguments.c_str()));
        if (value >= 0.0f) m_volume = clampf(value, 0.0f, 1.0f);
        m_audio.setMasterVolume(m_volume);
        saveSettings();
        setOutput("volume " + formatFloat(m_volume, 2));
        return true;
    }
    if (command == "settings") {
        char buffer[200];
        std::snprintf(buffer, sizeof(buffer),
                      "sensitivity %.3f deg/px, fov %.0f, preset %s, vsync %s (saved to %s)",
                      m_sensitivity, m_fieldOfView, m_renderer.preset().name.c_str(),
                      m_window.vsyncEnabled() ? "on" : "off", m_settingsPath.c_str());
        setOutput(buffer);
        return true;
    }
    if (command == "vsync") {
        const bool enabled = arguments != "off" && arguments != "0" && arguments != "false";
        m_window.setVsync(enabled);
        setOutput(enabled ? "vsync on" : "vsync off");
        return true;
    }
    if (command == "sensitivity") {
        const float value = static_cast<float>(std::atof(arguments.c_str()));
        if (value > 0.0f) m_sensitivity = clampf(value, kMinSensitivity, kMaxSensitivity);
        saveSettings();
        setOutput("sensitivity " + formatFloat(m_sensitivity, 3) + " deg/px (range " +
                  formatFloat(kMinSensitivity, 2) + " - " + formatFloat(kMaxSensitivity, 2) + ")");
        return true;
    }
    if (command == "fov") {
        const float value = static_cast<float>(std::atof(arguments.c_str()));
        if (value > 0.0f) m_fieldOfView = clampf(value, kMinFieldOfView, kMaxFieldOfView);
        saveSettings();
        setOutput("fov " + formatFloat(m_fieldOfView));
        return true;
    }
    if (command == "stats") {
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer),
                      "fps %.1f frame %.2f ms cpu %.2f ms draws %d tris %d", m_stats.framesPerSecond(),
                      m_stats.frameMilliseconds(), m_stats.cpuMilliseconds(), m_stats.drawCalls(),
                      m_stats.triangles());
        setOutput(buffer);
        return true;
    }
    if (command == "pos") {
        const glm::vec3 feet = m_player.feetPosition();
        char buffer[200];
        std::snprintf(buffer, sizeof(buffer),
                      "feet %.2f %.2f %.2f yaw %.1f pitch %.1f state %s grounded %s", feet.x, feet.y,
                      feet.z, m_player.yaw(), m_player.pitch(), playerStateName(m_player.state()),
                      m_player.grounded() ? "yes" : "no");
        setOutput(buffer);
        return true;
    }
    if (command == "screenshot") {
        setOutput(captureScreenshot("screenshot") ? "screenshot written" : "screenshot failed");
        return true;
    }
    if (command == "quit") {
        m_running = false;
        m_window.requestClose();
        return true;
    }
    setOutput("unknown command '" + command + "', try help");
    return false;
}

int GameApp::runBombFlow(double maxSeconds) {
    // The real simulation, no drawing. The player is scripted so each step of
    // the bomb flow happens for certain; everything else, the bots included,
    // plays normally.
    m_cursorCaptured = true;
    setScreen(Screen::Playing);
    const double step = m_fixedClock.step();
    Input& input = m_window.input();
    int failures = 0;
    const auto check = [&](const char* what, bool ok) {
        SF_INFO("BOMBFLOW %s: %s", ok ? "PASS" : "FAIL", what);
        if (!ok) ++failures;
    };
    const auto place = [&](const glm::vec3& feet, float yaw, float pitch) {
        m_player.teleport(feet, yaw, pitch);
        m_previousEyePosition = m_player.eyePosition();
        m_previousYawDegrees = yaw;
        m_previousPitchDegrees = pitch;
    };
    // Holding the other bodies still keeps each step of the flow deterministic:
    // no teammate grabbing the dropped bomb, no defender reaching it first.
    const auto pinBots = [&](bool defendersOnly) {
        for (size_t i = 0; i < m_bots.size() && i < m_botSpawnFeet.size(); ++i) {
            const int team = m_bots[i].team();
            if (defendersOnly && team != RoundManager::kDefendingTeam) continue;
            m_bots[i].spawn(m_botSpawnFeet[i], team == RoundManager::kAttackingTeam ? -90.0f : 90.0f);
            m_bots[i].setTeam(team);
        }
    };

    enum class Stage { Live, Drop, Away, Pickup, Plant, Fuse, Halftime, Defuse, Done };
    Stage stage = Stage::Live;
    double stageTime = 0.0;
    double elapsed = 0.0;
    double defuseSeen = 0.0;
    bool plantedSeen = false;
    bool playerHeldE = false;
    glm::vec3 spawnBefore(0.0f);
    int scoreBefore = 0;

    while (m_running && elapsed < maxSeconds && stage != Stage::Done) {
        // The scripted player stands in the open, so he is not allowed to die.
        m_playerHealth = 100.0f;
        m_playerAlive = true;
        input.injectKey(Key::E, false);
        input.injectKey(Key::G, false);
        stageTime += step;

        switch (stage) {
            case Stage::Live:
                if (m_round.phase() == RoundPhase::Live && m_round.roundNumber() == 1) {
                    check("player starts on the attacking side",
                          playerRole() == RoundManager::kAttackingTeam);
                    check("player starts the round carrying the bomb",
                          m_bombCarrier == -1 && m_round.bomb() == BombState::Carried);
                    place(m_bombSites.siteA + glm::vec3(0.6f, 0.0f, 0.6f), 225.0f, -18.0f);
                    stage = Stage::Drop;
                    stageTime = 0.0;
                }
                break;

            case Stage::Drop:
                pinBots(false);
                if (stageTime > 0.3) input.injectKey(Key::G, true);
                if (m_round.bomb() == BombState::Dropped) {
                    check("G drops the bomb on the ground", true);
                    check("a dropped bomb cannot be planted", m_round.plantProgress() == 0.0f);
                    place(m_bombSites.siteB, 225.0f, -10.0f);
                    stage = Stage::Away;
                    stageTime = 0.0;
                }
                break;

            case Stage::Away:
                pinBots(false);
                if (stageTime > 0.9) input.injectKey(Key::E, true);
                if (stageTime > 1.6) {
                    check("the use key away from the bomb changes nothing",
                          m_round.bomb() == BombState::Dropped && m_bombCarrier == -2);
                    place(m_bombPosition, 225.0f, -30.0f);
                    stage = Stage::Pickup;
                    stageTime = 0.0;
                }
                break;

            case Stage::Pickup:
                pinBots(false);
                input.injectKey(Key::E, true);
                if (m_round.bomb() == BombState::Carried) {
                    check("E picks the dropped bomb back up", m_bombCarrier == -1);
                    place(m_bombSites.siteA + glm::vec3(0.6f, 0.0f, 0.6f), 225.0f, -18.0f);
                    stage = Stage::Plant;
                    stageTime = 0.0;
                }
                break;

            case Stage::Plant:
                pinBots(false);
                input.injectKey(Key::E, true);
                if (m_round.bomb() == BombState::Planted) {
                    check("holding E on the site plants the bomb", true);
                    check("the planted bomb sits at the site",
                          glm::length(m_bombPosition - m_bombSites.siteA) < 2.6f);
                    stage = Stage::Fuse;
                    stageTime = 0.0;
                }
                break;

            case Stage::Fuse:
                pinBots(true);
                if (m_round.phase() == RoundPhase::Ended || m_round.matchOver()) {
                    check("a planted bomb wins the round by detonation",
                          m_round.lastReason() == RoundEndReason::BombDetonation &&
                              m_round.lastWinner() == RoundManager::kAttackingTeam);
                    check("the round win went to the attacking side",
                          m_round.score(RoundManager::kAttackingTeam) == 1);
                    spawnBefore = m_player.feetPosition();
                    stage = Stage::Halftime;
                    stageTime = 0.0;
                }
                break;

            case Stage::Halftime:
                // The squad's score just before the switch, so the check after
                // it proves the score followed the squad, not the side.
                if (m_round.phase() == RoundPhase::Halftime) scoreBefore = m_round.playerScore();
                if (m_round.sidesSwapped()) {
                    check("halftime switches the player to the defending side",
                          playerRole() == RoundManager::kDefendingTeam);
                    check("the player spawns on the other side of the map",
                          glm::length(m_player.feetPosition() - spawnBefore) > 20.0f);
                    check("the squad keeps its score across the switch",
                          m_round.playerScore() == scoreBefore);
                    check("halftime resets the wallet",
                          m_playerMoney == m_economy.rules().startingMoney);
                    check("an attacker carries the bomb after the switch",
                          m_bombCarrier >= 0 && m_round.bomb() == BombState::Carried);
                    stage = Stage::Defuse;
                    stageTime = 0.0;
                }
                break;

            case Stage::Defuse: {
                // The defending bots are held at their spawn, so the attacker
                // bots get the bomb down and the player is the only body that
                // can defuse it. This step is about the player's own defuse.
                pinBots(true);
                if (m_round.bomb() == BombState::Planted) {
                    place(m_bombPosition + glm::vec3(0.9f, 0.0f, 0.9f), 225.0f, -30.0f);
                    input.injectKey(Key::E, true);
                    if (playerAtBomb()) playerHeldE = true;
                    plantedSeen = true;
                    defuseSeen = std::max(defuseSeen, static_cast<double>(m_round.defuseProgress()));
                }
                if (plantedSeen && (m_round.phase() == RoundPhase::Ended || m_round.matchOver())) {
                    check("the defending player defuses the bomb and wins the round",
                          m_round.lastReason() == RoundEndReason::BombDefuse &&
                              m_round.lastWinner() == RoundManager::kDefendingTeam);
                    check("the defuse progress came from the player standing on the bomb",
                          defuseSeen > 0.9 && playerHeldE);
                    stage = Stage::Done;
                } else if (m_round.matchOver()) {
                    check("the match reached a defuse before it was decided", false);
                    stage = Stage::Done;
                }
                break;
            }

            case Stage::Done:
                break;
        }

        processInput(step);
        simulate(step);
        elapsed += step;
    }
    if (stage != Stage::Done) {
        check("the flow reached the end of the script", false);
        SF_INFO("BOMBFLOW stopped in stage %d after %.1f simulated seconds", static_cast<int>(stage),
                elapsed);
    }
    SF_INFO("BOMBFLOW_RESULT failures=%d elapsed=%.1f", failures, elapsed);
    return failures;
}

namespace {

/// 16-bit stereo WAV, so the probe's mix can be listened to outside the game.
bool writeWavStereo(const std::string& path, const std::vector<float>& interleaved,
                    unsigned int sampleRate) {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (!file) return false;
    const std::uint32_t frames = static_cast<std::uint32_t>(interleaved.size() / 2);
    const std::uint32_t dataBytes = frames * 4;
    auto write32 = [file](std::uint32_t value) { std::fwrite(&value, 4, 1, file); };
    auto write16 = [file](std::uint16_t value) { std::fwrite(&value, 2, 1, file); };
    std::fwrite("RIFF", 1, 4, file);
    write32(36 + dataBytes);
    std::fwrite("WAVEfmt ", 1, 8, file);
    write32(16);
    write16(1);
    write16(2);
    write32(sampleRate);
    write32(sampleRate * 4);
    write16(4);
    write16(16);
    std::fwrite("data", 1, 4, file);
    write32(dataBytes);
    for (float value : interleaved) {
        const float clamped = std::clamp(value, -1.0f, 1.0f);
        const auto sample = static_cast<std::int16_t>(clamped * 32767.0f);
        std::fwrite(&sample, 2, 1, file);
    }
    std::fclose(file);
    return true;
}

} // namespace

int GameApp::runAudioProbe() {
    // Places one shot at eight points around the listener, prints the per-ear
    // gains the mixer would use, and mixes two of them to a file so the panning
    // and the distance falloff can be heard and not only read.
    int failures = 0;
    const auto check = [&](const char* what, bool ok) {
        SF_INFO("AUDIOPROBE %s: %s", ok ? "PASS" : "FAIL", what);
        if (!ok) ++failures;
    };
    const glm::vec3 listener(0.0f, 1.6f, 0.0f);
    const glm::vec3 right(1.0f, 0.0f, 0.0f);
    const glm::vec3 forward(0.0f, 0.0f, 1.0f);

    struct Probe {
        const char* name;
        glm::vec3 offset;
    };
    const Probe probes[] = {
        {"in front, 3 m", glm::vec3(0.0f, 0.0f, 3.0f)},
        {"to the right, 3 m", glm::vec3(3.0f, 0.0f, 0.0f)},
        {"to the left, 3 m", glm::vec3(-3.0f, 0.0f, 0.0f)},
        {"behind, 3 m", glm::vec3(0.0f, 0.0f, -3.0f)},
        {"right, 10 m", glm::vec3(10.0f, 0.0f, 0.0f)},
        {"left, 10 m", glm::vec3(-10.0f, 0.0f, 0.0f)},
        {"right, 30 m", glm::vec3(30.0f, 0.0f, 0.0f)},
        {"right, 60 m", glm::vec3(60.0f, 0.0f, 0.0f)},
        {"10 deg off centre, 5 m", glm::vec3(0.87f, 0.0f, 4.92f)},
        {"behind, 5 m", glm::vec3(0.0f, 0.0f, -5.0f)},
    };
    float frontLeft = 0.0f;
    float frontRight = 0.0f;
    float rightLeft = 0.0f;
    float rightRight = 0.0f;
    float nearAttenuation = 0.0f;
    float farAttenuation = 1.0f;
    for (const Probe& probe : probes) {
        const Audio::SpatialGains gains =
            Audio::spatialGains(listener + probe.offset, listener, right, forward);
        SF_INFO("AUDIOPROBE %-18s distance %5.1f m  attenuation %.3f  left %.3f  right %.3f",
                probe.name, gains.distance, gains.attenuation, gains.left, gains.right);
        if (probe.offset == glm::vec3(0.0f, 0.0f, 3.0f)) {
            frontLeft = gains.left;
            frontRight = gains.right;
            nearAttenuation = gains.attenuation;
        }
        if (probe.offset == glm::vec3(3.0f, 0.0f, 0.0f)) {
            rightLeft = gains.left;
            rightRight = gains.right;
        }
        if (probe.offset.x > 50.0f) farAttenuation = gains.attenuation;
    }
    check("a sound straight ahead is equal in both ears",
          std::fabs(frontLeft - frontRight) < 0.001f && frontLeft > 0.1f);
    check("a sound on the right is louder in the right ear", rightRight > rightLeft * 2.0f);
    check("a sound 60 m away is silent", farAttenuation <= 0.0f);
    check("a sound 3 m away is louder than the same sound at the limit", nearAttenuation > 0.2f);

    // The two cases that actually go wrong in a round.
    const Audio::SpatialGains justOff =
        Audio::spatialGains(listener + glm::vec3(0.87f, 0.0f, 4.92f), listener, right, forward);
    const float offCentrePan = std::fabs(justOff.right - justOff.left) / justOff.right;
    SF_INFO("AUDIOPROBE 10 deg off centre: left %.3f right %.3f, %.0f%% difference",
            justOff.left, justOff.right, offCentrePan * 100.0f);
    check("a sound 10 degrees off centre is barely panned", offCentrePan < 0.20f);

    const Audio::SpatialGains inFront =
        Audio::spatialGains(listener + glm::vec3(0.0f, 0.0f, 5.0f), listener, right, forward);
    const Audio::SpatialGains behindListener =
        Audio::spatialGains(listener + glm::vec3(0.0f, 0.0f, -5.0f), listener, right, forward);
    SF_INFO("AUDIOPROBE same 5 m: in front %.3f, behind %.3f", inFront.attenuation,
            behindListener.attenuation);
    check("a sound behind the player is quieter than the same sound in front",
          behindListener.attenuation < inFront.attenuation * 0.85f);

    // What the mixer costs on this machine, and what happens when a firefight
    // wants more voices than there are.
    float mixMs = 0.0f;
    const double load = m_audio.benchmarkMix(Audio::kMaxVoices, 512, &mixMs);
    SF_INFO("AUDIOPROBE %d voices, 512 frames: %.3f ms of mixer work, %.1f%% of the 10.67 ms buffer",
            Audio::kMaxVoices, mixMs, load);
    check("a full 24-voice buffer costs well under the time it has", load < 50.0);

    for (int i = 0; i < Audio::kMaxVoices; ++i) {
        m_audio.play(SoundId::RifleShot, 0.2f);
    }
    const int busy = m_audio.activeVoices();
    m_audio.playAt(SoundId::SniperShot, listener + glm::vec3(1.0f, 0.0f, 1.0f), 1.0f);
    const int afterSteal = m_audio.activeVoices();
    SF_INFO("AUDIOPROBE voices busy %d, after a louder sound arrives %d", busy, afterSteal);
    check("a loud sound still gets a voice when every voice is busy",
          busy == Audio::kMaxVoices && afterSteal == Audio::kMaxVoices);

    // The volume setting has to reach the mix, not just the label in Settings.
    float loudPeak = 0.0f;
    float quietPeak = 0.0f;
    m_audio.setMasterVolume(0.8f);
    m_audio.benchmarkMix(4, 512, nullptr, &loudPeak);
    m_audio.setMasterVolume(0.2f);
    m_audio.benchmarkMix(4, 512, nullptr, &quietPeak);
    m_audio.setMasterVolume(0.8f);
    const float ratio = quietPeak > 1e-5f ? loudPeak / quietPeak : 0.0f;
    SF_INFO("AUDIOPROBE volume 0.8 peaks %.4f, volume 0.2 peaks %.4f, ratio %.2f", loudPeak,
            quietPeak, ratio);
    check("turning the volume down really turns the mix down", ratio > 3.4f && ratio < 4.6f);

    // Mix the same shot from the left and from the right, through the same gains
    // the mixer uses, into two files.
    const Sound& shot = m_audio.sound(SoundId::RifleShot);
    check("the rifle shot is loaded and not silence", !shot.samples.empty());
    if (!shot.samples.empty()) {
        std::string directory =
            m_options.screenshotDirectory.empty() ? "." : m_options.screenshotDirectory;
        const auto mixAt = [&](const glm::vec3& source, const std::string& path) {
            const Audio::SpatialGains gains = Audio::spatialGains(source, listener, right, forward);
            const std::size_t frames = shot.samples.size() / shot.channels;
            std::vector<float> interleaved(frames * 2, 0.0f);
            for (std::size_t i = 0; i < frames; ++i) {
                const float mono = shot.samples[i * shot.channels];
                interleaved[i * 2 + 0] = mono * gains.left;
                interleaved[i * 2 + 1] = mono * gains.right;
            }
            return writeWavStereo(path, interleaved, shot.sampleRate);
        };
        const bool leftWritten = mixAt(listener + glm::vec3(-4.0f, 0.0f, 0.0f),
                                       directory + "/audio-shot-from-left.wav");
        const bool rightWritten = mixAt(listener + glm::vec3(4.0f, 0.0f, 0.0f),
                                        directory + "/audio-shot-from-right.wav");
        check("both probe mixes were written", leftWritten && rightWritten);
        SF_INFO("AUDIOPROBE wrote %s/audio-shot-from-left.wav and audio-shot-from-right.wav",
                directory.c_str());
    }
    SF_INFO("AUDIOPROBE_RESULT failures=%d", failures);
    return failures;
}

ShotOutcome GameApp::firePlayerShot(const ShotRequest& shot) {
    const float yawRadians = radiansf(m_player.yaw());
    const float pitchRadians = radiansf(m_player.pitch());
    const glm::vec3 forward(std::cos(yawRadians) * std::cos(pitchRadians), std::sin(pitchRadians),
                            std::sin(yawRadians) * std::cos(pitchRadians));
    glm::vec3 right = glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f));
    if (glm::dot(right, right) < 1e-6f) right = glm::cross(forward, glm::vec3(1.0f, 0.0f, 0.0f));
    right = glm::normalize(right);
    const glm::vec3 muzzleOffset = CombatSystem::muzzleOffsetFromEye();
    const glm::vec3 muzzle =
        m_player.eyePosition() + right * muzzleOffset.x + glm::vec3(0.0f, muzzleOffset.y, 0.0f);

    // Every body the shot can hit goes into one list, so a bot takes exactly the
    // damage a practice target at the same range would.
    std::vector<HitTarget> bodies;
    bodies.reserve(m_bots.size() + m_remotePlayers.size());
    for (size_t i = 0; i < m_bots.size(); ++i) {
        if (!m_bots[i].alive()) continue;
        bodies.push_back(HitTarget::humanoid(static_cast<int>(i), m_bots[i].team(), true,
                                             m_bots[i].feetPosition(),
                                             m_bots[i].config().bodyRadius,
                                             m_bots[i].config().bodyHeight));
    }
    for (const RemotePlayer& remote : m_remotePlayers) {
        if (!remote.alive) continue;
        bodies.push_back(HitTarget::humanoid(
            kRemoteHitHandleBase + static_cast<int>(remote.id), remote.team, true,
            remote.controller.feetPosition(), remote.controller.capsule().radius,
            remote.controller.capsule().height));
    }
    const ShotOutcome outcome =
        m_combat.resolveShot(shot, muzzle, forward, m_world, &m_lines, bodies, playerRole(), true);

    for (const TargetHit& hit : outcome.targetHits) {
        if (hit.handle >= kRemoteHitHandleBase) {
            const std::uint32_t targetId = static_cast<std::uint32_t>(hit.handle - kRemoteHitHandleBase);
            for (RemotePlayer& remote : m_remotePlayers) {
                if (remote.id != targetId || !remote.alive) continue;
                remote.health -= hit.damage;
                const bool killed = remote.health <= 0.0f;
                if (killed) {
                    remote.health = 0.0f;
                    remote.alive = false;
                    remote.input = PlayerInputState();
                    SF_INFO("Network: you killed player %u", remote.id);
                }
                m_combat.registerExternalHit(hit.damage, killed, "PLAYER", hit.headshot);
                m_audio.play(killed ? SoundId::KillMarker : SoundId::HitMarker, 0.8f);
                m_botHitTimer = 0.16f;
                break;
            }
            continue;
        }
        if (hit.handle < 0 || static_cast<size_t>(hit.handle) >= m_bots.size()) continue;
        Bot& bot = m_bots[static_cast<size_t>(hit.handle)];
        if (!bot.alive()) continue;
        const bool killed = bot.applyDamage(hit.damage);
        m_botHitTimer = 0.16f;
        m_combat.registerExternalHit(hit.damage, killed, "BOT", hit.headshot);
        m_audio.play(killed ? SoundId::KillMarker : SoundId::HitMarker, 0.8f);
        if (killed) {
            ++m_botKills;
            m_playerMoney = m_economy.awardKill(playerRole(), m_playerMoney, false);
            // The gun in its hands is the gun on the floor, whichever side fired
            // the shot that killed it.
            if (!bot.weaponId().empty()) {
                dropWeapon(bot.weaponId(), bot.feetPosition(), bot.magazineAmmo());
            }
            SF_INFO("Bot down (%s), dropped %s, %d bot kills, $%d",
                    hit.headshot ? "headshot" : "body hit", bot.weaponId().c_str(), m_botKills,
                    m_playerMoney);
        }
    }
    return outcome;
}

int GameApp::runCombatCheck() {
    // Headless: one bot in an open lane, shot through the same path the trigger
    // uses. The unit tests cover the resolver; this covers the wiring, so a bot
    // cannot go back to taking flat damage the resolver never produced.
    const glm::vec3 stand = m_player.feetPosition();
    glm::vec3 spot(0.0f);
    bool foundSpot = false;
    for (int attempt = 0; attempt < 24 && !foundSpot; ++attempt) {
        const float yaw = static_cast<float>(attempt) * 15.0f;
        const glm::vec3 forward = viewForward(yaw, -4.0f);
        glm::vec3 flat(forward.x, 0.0f, forward.z);
        if (glm::length(flat) < 1e-3f) continue;
        flat = glm::normalize(flat);
        const glm::vec3 candidate = m_nav.nearestWalkable(stand + flat * 10.0f);
        const glm::vec3 from = stand + glm::vec3(0.0f, 1.62f, 0.0f);
        const glm::vec3 to = candidate + glm::vec3(0.0f, 1.30f, 0.0f);
        const glm::vec3 delta = to - from;
        const float distance = glm::length(delta);
        if (distance < 6.0f) continue;
        RayHit hit;
        if (m_world.raycast(from, delta / distance, distance, &hit)) continue;
        spot = candidate;
        foundSpot = true;
    }
    if (!foundSpot) {
        SF_INFO("COMBAT_CHECK_FAIL no open lane");
        return 1;
    }

    const auto aimAt = [&](const glm::vec3& point) {
        const glm::vec3 delta = point - m_player.eyePosition();
        const float flat = std::sqrt(delta.x * delta.x + delta.z * delta.z);
        m_player.setViewAngles(degreesf(std::atan2(delta.z, delta.x)),
                               degreesf(std::atan2(delta.y, flat)));
    };

    int failures = 0;
    Bot bot;
    bot.configure(difficultyConfig(Difficulty::Regular));
    bot.setTeam(1);
    bot.spawn(spot, 0.0f);
    m_bots.clear();
    m_bots.push_back(bot);

    ShotRequest shot;
    shot.fired = true;
    shot.pellets = 1;
    shot.damage = 25.0f;
    shot.headshotMultiplier = 4.0f;
    shot.range = 100.0f;
    shot.falloffStart = 100.0f;
    shot.falloffEnd = 100.0f;
    shot.falloffMin = 1.0f;

    aimAt(spot + glm::vec3(0.0f, 1.0f, 0.0f));
    const float beforeBody = m_bots[0].health();
    const ShotOutcome body = firePlayerShot(shot);
    const float bodyDrop = beforeBody - m_bots[0].health();
    SF_INFO("COMBAT_CHECK body hits=%zu damage=%.1f healthDrop=%.1f", body.targetHits.size(),
            body.damage, bodyDrop);
    if (body.targetHits.size() != 1 || std::fabs(bodyDrop - 25.0f) > 0.01f) {
        SF_INFO("COMBAT_CHECK_FAIL a body shot must land once for its full damage");
        ++failures;
    }
    if (body.headshot) {
        SF_INFO("COMBAT_CHECK_FAIL a chest shot read as a headshot");
        ++failures;
    }

    m_bots[0].spawn(spot, 0.0f);
    aimAt(spot + glm::vec3(0.0f, 1.65f, 0.0f));
    const ShotOutcome head = firePlayerShot(shot);
    const bool headFlag = !head.targetHits.empty() && head.targetHits[0].headshot;
    SF_INFO("COMBAT_CHECK head hits=%zu headshot=%d damage=%.1f", head.targetHits.size(),
            headFlag ? 1 : 0, head.damage);
    if (!headFlag || std::fabs(head.damage - 100.0f) > 0.01f) {
        SF_INFO("COMBAT_CHECK_FAIL a head shot must take the head multiplier");
        ++failures;
    }

    // A shotgun blast at this range has to put more than one pellet into the body.
    m_bots[0].spawn(spot, 0.0f);
    aimAt(spot + glm::vec3(0.0f, 1.0f, 0.0f));
    ShotRequest blast = shot;
    blast.pellets = 8;
    blast.spreadDegrees = 1.2f;
    blast.damage = 6.0f;
    blast.headshotMultiplier = 1.0f;
    const ShotOutcome pellets = firePlayerShot(blast);
    SF_INFO("COMBAT_CHECK shotgun pellets=%zu damage=%.1f", pellets.targetHits.size(),
            pellets.damage);
    if (pellets.targetHits.size() < 2) {
        SF_INFO("COMBAT_CHECK_FAIL the shotgun reached a bot with a single pellet");
        ++failures;
    }

    // Kill a bot that is carrying a known weapon: what it leaves behind has to be
    // that weapon and nothing else.
    m_bots[0].spawn(spot, 0.0f);
    m_bots[0].setTeam(1);
    const WeaponDefinition* carried = m_weaponDatabase.find("sniper");
    if (carried) m_bots[0].setWeapon(*carried);
    aimAt(spot + glm::vec3(0.0f, 1.0f, 0.0f));
    ShotRequest lethal = shot;
    lethal.damage = 200.0f;
    const size_t dropsBefore = m_groundWeapons.size();
    firePlayerShot(lethal);
    const bool dropped =
        m_groundWeapons.size() > dropsBefore && m_groundWeapons.back().id == "sniper";
    SF_INFO("COMBAT_CHECK drop carried=%s dropped=%s", m_bots[0].weaponId().c_str(),
            m_groundWeapons.empty() ? "none" : m_groundWeapons.back().id.c_str());
    if (!dropped) {
        SF_INFO("COMBAT_CHECK_FAIL a dead bot did not leave the weapon it was carrying");
        ++failures;
    }

    // A teammate in the line takes no damage from the player's shot.
    m_bots[0].spawn(spot, 0.0f);
    m_bots[0].setTeam(playerRole());
    aimAt(spot + glm::vec3(0.0f, 1.0f, 0.0f));
    const float beforeFriendly = m_bots[0].health();
    const ShotOutcome friendly = firePlayerShot(shot);
    const float friendlyDrop = beforeFriendly - m_bots[0].health();
    SF_INFO("COMBAT_CHECK friendly hits=%zu healthDrop=%.1f blocked=%d", friendly.targetHits.size(),
            friendlyDrop, friendly.friendlyBlocked ? 1 : 0);
    if (friendlyDrop > 0.01f || !friendly.targetHits.empty()) {
        SF_INFO("COMBAT_CHECK_FAIL a teammate took damage from the player's shot");
        ++failures;
    }

    m_bots.clear();
    SF_INFO("COMBAT_CHECK_RESULT failures=%d", failures);
    return failures;
}

int GameApp::runBombSiteCheck(double maxSeconds) {
    // The real simulation, no drawing: does the attacking side pick a site, does
    // the carrier walk to it, and does it plant there. Run once per site with the
    // defenders taken out of the way, so the answer is about navigation and the
    // plant, not about who won the fight. Then once more with the defenders alive
    // to see them answer a plant at the far site.
    m_cursorCaptured = true;
    setScreen(Screen::Playing);
    const double step = m_fixedClock.step();
    int failures = 0;

    const auto startRound = [&](int site) {
        m_forcedBombSite = site;
        m_bombPlanValid = false;
        m_bombPlanTimer = 0.0f;
        RoundConfig config;
        config.roundsToWin = 7;
        config.halftimeAfter = 6;
        m_round.reset(config);
        m_economy.reset(EconomyRules());
        m_botMoney.clear();
        spawnBots(static_cast<int>(m_bots.size()));
        m_roundSettled = true;
        m_bombCarrier = -2;
        for (std::size_t i = 0; i < m_bots.size(); ++i) {
            if (m_bots[i].team() == RoundManager::kAttackingTeam) {
                m_bombCarrier = static_cast<int>(i);
                break;
            }
        }
        return m_bombCarrier >= 0;
    };

    // The defenders are held in a far corner, alive but out of the way: killing
    // them would end the round by elimination before the carrier took a step.
    const glm::vec3 holdingPen = m_nav.nearestWalkable(glm::vec3(-30.0f, 0.0f, 30.0f));
    const auto pinDefenders = [&]() {
        for (Bot& bot : m_bots) {
            if (bot.team() != RoundManager::kDefendingTeam) continue;
            bot.spawn(holdingPen, 0.0f);
            bot.setTeam(RoundManager::kDefendingTeam);
        }
    };

    for (int site = 0; site < 2; ++site) {
        if (!startRound(site)) {
            SF_INFO("BOMBSITE_FAIL no attacking bot to carry the bomb");
            ++failures;
            continue;
        }
        pinDefenders();
        const glm::vec3 target = site == 0 ? m_bombSites.siteA : m_bombSites.siteB;
        const glm::vec3 other = site == 0 ? m_bombSites.siteB : m_bombSites.siteA;
        bool planted = false;
        glm::vec3 plantedAt(0.0f);
        double elapsed = 0.0;
        while (m_running && elapsed < maxSeconds && !planted) {
            m_playerHealth = 100.0f;
            m_playerAlive = true;
            pinDefenders();
            processInput(step);
            simulate(step);
            elapsed += step;
            if (m_round.bomb() == BombState::Planted) {
                planted = true;
                plantedAt = m_bombPosition;
            } else if (m_round.phase() == RoundPhase::Ended) {
                break;
            }
        }
        const float distanceToTarget = glm::length(plantedAt - target);
        const float distanceToOther = glm::length(plantedAt - other);
        SF_INFO("BOMBSITE site=%s planted=%d distanceToSite=%.2f distanceToOtherSite=%.2f "
                "planA=%.2f planB=%.2f time=%.1fs",
                site == 0 ? "A" : "B", planted ? 1 : 0, distanceToTarget, distanceToOther,
                m_bombPlan.scoreA.total, m_bombPlan.scoreB.total, elapsed);
        if (!planted) {
            SF_INFO("BOMBSITE_FAIL the carrier never planted at site %s", site == 0 ? "A" : "B");
            ++failures;
        } else if (distanceToTarget > 2.6f) {
            SF_INFO("BOMBSITE_FAIL planted %.1f m from the site it was walking to",
                    distanceToTarget);
            ++failures;
        }
    }

    // Defenders have to answer a plant at the far site, not stand at the near one.
    // The carrier is put on the site so the plant is certain, and the defenders
    // are left exactly as a round leaves them; the question is whether they turn
    // up at the bomb, not whether they win the fight on the way.
    if (startRound(1)) {
        m_bots[static_cast<std::size_t>(m_bombCarrier)].spawn(m_bombSites.siteB, 0.0f);
        m_bots[static_cast<std::size_t>(m_bombCarrier)].setTeam(RoundManager::kAttackingTeam);
        bool planted = false;
        double elapsed = 0.0;
        while (m_running && elapsed < maxSeconds && !planted) {
            m_playerHealth = 100.0f;
            m_playerAlive = true;
            processInput(step);
            simulate(step);
            elapsed += step;
            if (m_round.bomb() == BombState::Planted) planted = true;
            else if (m_round.phase() == RoundPhase::Ended) break;
        }
        int responders = 0;
        double responseTime = -1.0;
        const glm::vec3 bombAt = m_bombPosition;
        const double plantAt = elapsed;
        while (m_running && planted && elapsed < plantAt + 45.0 &&
               m_round.phase() == RoundPhase::Live) {
            m_playerHealth = 100.0f;
            m_playerAlive = true;
            processInput(step);
            simulate(step);
            elapsed += step;
            for (const Bot& bot : m_bots) {
                if (!bot.alive() || bot.team() != RoundManager::kDefendingTeam) continue;
                if (glm::length(bot.feetPosition() - bombAt) <= 3.0f) {
                    ++responders;
                    if (responseTime < 0.0) responseTime = elapsed - plantAt;
                    break;
                }
            }
            if (responders > 0) break;
        }
        SF_INFO("BOMBSITE defenders answered the far-site plant: planted=%d responders=%d at %.1fs",
                planted ? 1 : 0, responders, responseTime);
        if (!planted) {
            SF_INFO("BOMBSITE_FAIL no plant to answer");
            ++failures;
        } else if (responders == 0) {
            SF_INFO("BOMBSITE_FAIL defenders never came to the bomb at site B");
            ++failures;
        }
    } else {
        SF_INFO("BOMBSITE_FAIL no attacking bot for the defender response check");
        ++failures;
    }

    // Natural selection, no forcing: told that the near site is held, the plan has
    // to choose the other one on its own.
    m_forcedBombSite = -1;
    if (startRound(-1)) {
        for (Bot& bot : m_bots) {
            if (bot.team() == RoundManager::kAttackingTeam) {
                bot.investigate(m_bombSites.siteA);
                break;
            }
        }
        m_bombPlanValid = false;
        m_bombPlanTimer = 0.0f;
        double elapsed = 0.0;
        while (m_running && elapsed < 4.0) {
            m_playerHealth = 100.0f;
            m_playerAlive = true;
            processInput(step);
            simulate(step);
            elapsed += step;
        }
        SF_INFO("BOMBSITE natural choice with A reported held: site=%s planA=%.2f planB=%.2f",
                m_bombPlan.site == 0 ? "A" : "B", m_bombPlan.scoreA.total,
                m_bombPlan.scoreB.total);
        if (m_bombPlan.site != 1) {
            SF_INFO("BOMBSITE_FAIL the plan went to the site it was told was held");
            ++failures;
        }
    } else {
        SF_INFO("BOMBSITE_FAIL no attacking bot for the natural choice check");
        ++failures;
    }

    m_forcedBombSite = -1;
    SF_INFO("BOMBSITE_RESULT failures=%d", failures);
    return failures;
}

int GameApp::runDuelCheck(double seconds) {
    // A fixed duel: the player stands in the open, does not move and does not
    // shoot back, and one enemy bot starts 20 m away. Same ground, same seed,
    // every level. What changes is the level and nothing else.
    const float step = static_cast<float>(m_fixedClock.step());
    const glm::vec3 stand = m_player.feetPosition();
    glm::vec3 spot(0.0f);
    bool foundSpot = false;
    for (int attempt = 0; attempt < 24 && !foundSpot; ++attempt) {
        const float yaw = static_cast<float>(attempt) * 15.0f;
        const glm::vec3 forward = viewForward(yaw, -4.0f);
        glm::vec3 flat(forward.x, 0.0f, forward.z);
        if (glm::length(flat) < 1e-3f) continue;
        flat = glm::normalize(flat);
        const glm::vec3 candidate = m_nav.nearestWalkable(stand + flat * 20.0f);
        const glm::vec3 from = candidate + glm::vec3(0.0f, 1.62f, 0.0f);
        const glm::vec3 to = stand + glm::vec3(0.0f, 1.30f, 0.0f);
        const glm::vec3 delta = to - from;
        const float distance = glm::length(delta);
        if (distance < 15.0f) continue;
        RayHit hit;
        if (m_world.raycast(from, delta / distance, distance, &hit)) continue;
        spot = candidate;
        foundSpot = true;
    }
    if (!foundSpot) {
        SF_INFO("DUEL_CHECK_FAIL no open lane for the duel");
        return 1;
    }
    const float duelDistance = glm::length(spot - stand);
    int failures = 0;
    SF_INFO("DUEL_CHECK setup distance=%.1fm seconds=%.0f", duelDistance, seconds);
    for (int level = 0; level < kDifficultyCount; ++level) {
        const Difficulty difficulty = static_cast<Difficulty>(level);
        Bot bot;
        bot.configure(difficultyConfig(difficulty));
        bot.setTeam(1);
        // The table measures real combat, so the bot carries a real weapon: what
        // its level would buy with a starting wallet.
        // A representative mid-match wallet, so the level's own preference decides
        // what it carries instead of every level buying the cheapest pistol.
        constexpr int kDuelWallet = 5000;
        const std::string duelWeapon =
            selectBotWeapon(m_weaponDatabase, difficulty, kDuelWallet, 7u);
        if (const WeaponDefinition* definition = m_weaponDatabase.find(duelWeapon)) {
            bot.setWeapon(*definition);
        }
        bot.spawn(spot, 0.0f);
        std::vector<ActorView> actors(2);
        int shotsFired = 0;
        int hits = 0;
        float damage = 0.0f;
        float firstShot = -1.0f;
        float firstHit = -1.0f;
        float elapsed = 0.0f;
        while (elapsed < seconds) {
            actors[0].feet = stand;
            actors[0].eye = stand + glm::vec3(0.0f, 1.62f, 0.0f);
            actors[0].team = 0;
            actors[0].alive = true;
            actors[0].isPlayer = true;
            actors[0].madeNoise = false;
            actors[1].feet = bot.feetPosition();
            actors[1].eye = bot.eyePosition();
            actors[1].team = 1;
            actors[1].alive = bot.alive();
            std::vector<BotShot> shots;
            bot.update(step, m_nav, m_world, actors, 1, &shots);
            for (const BotShot& shot : shots) {
                ++shotsFired;
                if (firstShot < 0.0f) firstShot = elapsed;
                // The same resolver the live game uses, so this table measures
                // real combat rather than a second copy of the hit test.
                std::vector<HitTarget> bodies;
                bodies.push_back(HitTarget::humanoid(kPlayerHitHandle, 0, true, stand,
                                                     m_player.capsule().radius,
                                                     m_player.capsule().height));
                ShotRequest request;
                request.fired = true;
                request.pellets = 1;
                request.damage = shot.damage;
                request.headshotMultiplier = 1.0f;
                request.range = shot.range;
                request.falloffStart = shot.range;
                request.falloffEnd = shot.range;
                request.falloffMin = 1.0f;
                const ShotOutcome outcome = m_combat.resolveShot(request, shot.origin,
                                                                 shot.direction, m_world, nullptr,
                                                                 bodies, shot.team, false);
                for (const TargetHit& hit : outcome.targetHits) {
                    if (hit.handle != kPlayerHitHandle) continue;
                    ++hits;
                    damage += hit.damage;
                    if (firstHit < 0.0f) firstHit = elapsed;
                }
            }
            elapsed += step;
        }
        const float accuracy =
            shotsFired > 0 ? 100.0f * static_cast<float>(hits) / static_cast<float>(shotsFired) : 0.0f;
        SF_INFO("DUEL level=%s weapon=%s shots=%d hits=%d accuracy=%.1f%% damage=%.0f "
                "firstShot=%.2fs firstHit=%.2fs",
                difficultyName(difficulty), bot.weaponId().c_str(), shotsFired, hits, accuracy,
                damage, firstShot, firstHit);
        if (shotsFired <= 0) {
            SF_INFO("DUEL_CHECK_FAIL %s never fired", difficultyName(difficulty));
            ++failures;
        }
    }
    SF_INFO("DUEL_CHECK_RESULT failures=%d", failures);
    return failures;
}

int GameApp::runPickupFlow(double maxSeconds) {
    // Headless: a weapon on the floor, the player presses E, and the arsenal has
    // it. No drawing.
    m_cursorCaptured = true;
    setScreen(Screen::Playing);
    const double step = m_fixedClock.step();
    Input& input = m_window.input();
    int failures = 0;
    const auto check = [&](const char* what, bool ok) {
        SF_INFO("PICKUPFLOW %s: %s", ok ? "PASS" : "FAIL", what);
        if (!ok) ++failures;
    };
    const auto tick = [&](int steps) {
        for (int i = 0; i < steps; ++i) {
            processInput(step);
            simulate(step);
        }
    };

    enum class Stage { Live, Place, Approach, Take, Done };
    Stage stage = Stage::Live;
    double elapsed = 0.0;
    double stageTime = 0.0;
    const std::string target = "sniper";

    while (m_running && elapsed < maxSeconds && stage != Stage::Done) {
        m_playerHealth = 100.0f;
        m_playerAlive = true;
        input.injectKey(Key::E, false);
        stageTime += step;
        elapsed += step;

        switch (stage) {
            case Stage::Live: {
                if (m_round.phase() != RoundPhase::Live) {
                    tick(1);
                    break;
                }
                check("the player starts without the sniper", m_arsenal.current().id != target);
                stage = Stage::Place;
                stageTime = 0.0;
                break;
            }
            case Stage::Place: {
                const glm::vec3 forward = viewForward(m_player.yaw(), m_player.pitch());
                glm::vec3 flat(forward.x, 0.0f, forward.z);
                if (glm::length(flat) < 1e-3f) flat = glm::vec3(0.0f, 0.0f, 1.0f);
                flat = glm::normalize(flat);
                const glm::vec3 spot = m_player.feetPosition() + flat * 2.0f;
                dropWeapon(target, m_nav.nearestWalkable(spot), 3);
                check("the weapon is on the ground in front of the player", !m_groundWeapons.empty());
                check("the prompt knows what is in reach", weaponInReach() != nullptr);
                stage = Stage::Approach;
                stageTime = 0.0;
                break;
            }
            case Stage::Approach: {
                tick(1);
                if (stageTime > 0.5) {
                    // What he is holding goes down where he stands, carrying its
                    // own magazine. Taking a gun is a swap, not a free second gun.
                    const std::string previous = m_arsenal.current().id;
                    const int previousMagazine = m_arsenal.magazineAmmo();
                    input.injectKey(Key::E, true);
                    processInput(step);
                    simulate(step);
                    input.injectKey(Key::E, false);
                    tick(1);
                    check("the player is now holding it", m_arsenal.current().id == target);
                    check("he gets the rounds the gun was carrying",
                          m_arsenal.magazineAmmo() == 3);
                    const bool putDown = m_groundWeapons.size() == 1 &&
                                         m_groundWeapons.front().id == previous &&
                                         m_groundWeapons.front().magazine == previousMagazine;
                    check("the weapon he was holding is on the ground with its own magazine",
                          putDown);
                    stage = Stage::Take;
                    stageTime = 0.0;
                }
                break;
            }
            case Stage::Take: {
                tick(1);
                if (stageTime > 0.4) {
                    check("the prompt is gone while he looks at the lane",
                          weaponInReach() == nullptr);
                    // Look down at his feet: the gun he put down is there, and it
                    // comes back with the rounds it went down with.
                    m_player.setViewAngles(m_player.yaw(), -62.0f);
                    tick(2);
                    const GroundWeapon* back = weaponInReach();
                    check("looking down finds the weapon he put down",
                          back != nullptr && back->id != target);
                    const std::string swapped = m_arsenal.current().id;
                    input.injectKey(Key::E, true);
                    processInput(step);
                    simulate(step);
                    input.injectKey(Key::E, false);
                    tick(1);
                    check("it comes back in his hands", m_arsenal.current().id != swapped);
                    check("with the rounds it went down with", m_arsenal.magazineAmmo() > 0);
                    stage = Stage::Done;
                }
                break;
            }
            case Stage::Done:
                break;
        }
    }
    if (stage != Stage::Done) check("the pickup flow finished inside the time limit", false);
    SF_INFO("PICKUPFLOW_RESULT failures=%d elapsed=%.1f", failures, elapsed);
    return failures;
}

int GameApp::runGrenadeFlow(double maxSeconds) {
    // The real simulation, no drawing: buy the grenades in the buy phase, throw
    // them for real, and let the real bots react.
    m_cursorCaptured = true;
    setScreen(Screen::Playing);
    const double step = m_fixedClock.step();
    Input& input = m_window.input();
    int failures = 0;
    const auto check = [&](const char* what, bool ok) {
        SF_INFO("GRENADEFLOW %s: %s", ok ? "PASS" : "FAIL", what);
        if (!ok) ++failures;
    };
    const auto tick = [&](int steps) {
        for (int i = 0; i < steps; ++i) {
            processInput(step);
            simulate(step);
        }
    };

    int smokeIndex = -1;
    int flashIndex = -1;
    for (std::size_t i = 0; i < m_buyMenu.itemCount(); ++i) {
        if (m_buyMenu.item(i).id == "smoke") smokeIndex = static_cast<int>(i);
        if (m_buyMenu.item(i).id == "flash") flashIndex = static_cast<int>(i);
    }
    check("the buy menu sells a smoke and a flash", smokeIndex >= 0 && flashIndex >= 0);

    enum class Stage { Buy, Live, Look, Smoke, SmokeSight, Flash, FlashBlind, Expire, Done };
    Stage stage = Stage::Buy;
    double stageTime = 0.0;
    double elapsed = 0.0;
    bool sawPlayerBefore = false;
    bool smokeThrown = false;
    bool blindSeen = false;
    float blindSeconds = 0.0f;
    glm::vec3 cloudCentre(0.0f);
    glm::vec3 botFeet(0.0f);

    while (m_running && elapsed < maxSeconds && stage != Stage::Done) {
        m_playerHealth = 100.0f;
        m_playerAlive = true;
        input.injectKey(Key::F, false);
        input.injectKey(Key::V, false);
        stageTime += step;
        elapsed += step;

        switch (stage) {
            case Stage::Buy: {
                if (m_round.phase() != RoundPhase::Buy) break;
                const int moneyBefore = m_playerMoney;
                if (smokeIndex >= 0) buyItem(static_cast<std::size_t>(smokeIndex));
                if (flashIndex >= 0) buyItem(static_cast<std::size_t>(flashIndex));
                check("buying a smoke and a flash takes their two prices",
                      m_playerMoney == moneyBefore - BuyMenu::kSmokePrice - BuyMenu::kFlashPrice);
                check("the smoke and the flash are carried", m_smokeGrenades == 1 && m_flashGrenades == 1);
                // Buying the same smoke twice must be refused, not charged.
                const int moneyAfter = m_playerMoney;
                if (smokeIndex >= 0) buyItem(static_cast<std::size_t>(smokeIndex));
                check("a second smoke is refused and costs nothing",
                      m_playerMoney == moneyAfter && m_smokeGrenades == 1);
                stage = Stage::Live;
                stageTime = 0.0;
                break;
            }
            case Stage::Live: {
                if (m_round.phase() != RoundPhase::Live) {
                    tick(1);
                    break;
                }
                // Stand in the open at site A, put one defender straight ahead
                // and let the real bot perception decide what it can see.
                const glm::vec3 stand = m_bombSites.siteA + glm::vec3(0.6f, 0.0f, 0.6f);
                // Pick a facing with a clear 14 m of walkable floor in front of
                // the player, so the test measures smoke and not a wall.
                float chosenYaw = 225.0f;
                glm::vec3 chosenFeet = stand;
                bool found = false;
                for (int attempt = 0; attempt < 8 && !found; ++attempt) {
                    const float yaw = 225.0f + static_cast<float>(attempt) * 45.0f;
                    const glm::vec3 forward = viewForward(yaw, -4.0f);
                    const glm::vec3 probe = stand + glm::vec3(0.0f, 1.62f, 0.0f) + forward * 14.0f;
                    const glm::vec3 snapped =
                        m_nav.nearestWalkable(glm::vec3(probe.x, stand.y, probe.z));
                    if (glm::length(snapped - glm::vec3(probe.x, stand.y, probe.z)) > 1.5f) continue;
                    const glm::vec3 eye = stand + glm::vec3(0.0f, 1.62f, 0.0f);
                    const glm::vec3 target = snapped + glm::vec3(0.0f, 1.62f, 0.0f);
                    const glm::vec3 toTarget = target - eye;
                    const float distance = glm::length(toTarget);
                    RayHit hit;
                    if (m_world.raycast(eye, toTarget / distance, distance, &hit) && hit.hit) continue;
                    chosenYaw = yaw;
                    chosenFeet = snapped;
                    found = true;
                }
                SF_INFO("GRENADEFLOW stand %.1f %.1f %.1f yaw %.0f bot at %.1f %.1f %.1f clear=%d",
                        stand.x, stand.y, stand.z, chosenYaw, chosenFeet.x, chosenFeet.y,
                        chosenFeet.z, found ? 1 : 0);
                m_player.teleport(stand, chosenYaw, -4.0f);
                m_previousEyePosition = m_player.eyePosition();
                m_previousYawDegrees = m_player.yaw();
                m_previousPitchDegrees = m_player.pitch();
                botFeet = chosenFeet;
                if (!m_bots.empty()) {
                    m_bots[0].setTeam(RoundManager::kDefendingTeam);
                    const glm::vec3 toPlayer = m_player.feetPosition() - botFeet;
                    const float yaw = degreesf(std::atan2(toPlayer.z, toPlayer.x));
                    m_bots[0].spawn(botFeet, yaw);
                }
                stage = Stage::Look;
                stageTime = 0.0;
                break;
            }
            case Stage::Look: {
                tick(30);
                sawPlayerBefore = !m_bots.empty() && m_bots[0].canSeeTarget();
                check("the bot can see the player with clear air between them", sawPlayerBefore);
                if (!sawPlayerBefore) {
                    stage = Stage::Done;
                    break;
                }
                stage = Stage::Smoke;
                stageTime = 0.0;
                break;
            }
            case Stage::Smoke: {
                if (stageTime < step * 1.5) {
                    input.injectKey(Key::F, true);
                    processInput(step);
                    simulate(step);
                    input.injectKey(Key::F, false);
                    break;
                }
                if (!smokeThrown) {
                    smokeThrown = true;
                    check("the smoke leaves the hand and is taken off the count",
                          m_smokeGrenades == 0);
                }
                tick(1);
                if (!m_grenades.clouds().empty()) {
                    cloudCentre = m_grenades.clouds().front().center;
                    const glm::vec3 forward = viewForward(m_player.yaw(), m_player.pitch());
                    const float distance = glm::length(cloudCentre - m_player.eyePosition());
                    const float side = glm::dot(cloudCentre - m_player.eyePosition(), forward);
                    SF_INFO("GRENADEFLOW smoke cloud %.1fm away, %.1fm along the view", distance,
                            side);
                    check("the smoke cloud lands in front of the player and short of the bot",
                          side > 2.0f && side < glm::length(botFeet - m_player.feetPosition()));
                    stage = Stage::SmokeSight;
                    stageTime = 0.0;
                    break;
                }
                if (stageTime > 8.0) {
                    check("the smoke cloud went up", false);
                    stage = Stage::Done;
                }
                break;
            }
            case Stage::SmokeSight: {
                // Let the cloud fill out, then give the bot a few steps to lose
                // the player behind it.
                if (stageTime < 2.0) {
                    tick(1);
                    break;
                }
                tick(20);
                const bool stillSees = !m_bots.empty() && m_bots[0].canSeeTarget();
                const float coverage = smokeCoverage(m_grenades.clouds(), m_player.eyePosition(),
                                                     m_bots.empty() ? m_player.eyePosition()
                                                                    : m_bots[0].eyePosition());
                SF_INFO("GRENADEFLOW smoke covers %.0f%% of the sight line", coverage * 100.0f);
                check("the bot loses the player through the smoke", !stillSees);
                check("the smoke covers a real slice of the sight line", coverage > 0.35f);
                stage = Stage::Flash;
                stageTime = 0.0;
                break;
            }
            case Stage::Flash: {
                if (stageTime < step * 1.5) {
                    input.injectKey(Key::V, true);
                    processInput(step);
                    simulate(step);
                    input.injectKey(Key::V, false);
                    break;
                }
                check("the flash leaves the hand and is taken off the count", m_flashGrenades == 0);
                stage = Stage::FlashBlind;
                stageTime = 0.0;
                break;
            }
            case Stage::FlashBlind: {
                tick(1);
                if (!m_bots.empty() && m_bots[0].blindTimer() > 0.0f) {
                    blindSeen = true;
                    blindSeconds = m_bots[0].blindTimer();
                }
                if (blindSeen || stageTime > 4.0) {
                    SF_INFO("GRENADEFLOW bot blind for %.2fs, player blind for %.2fs", blindSeconds,
                            m_flashBlind);
                    check("the flash blinds the bot", blindSeen);
                    check("the flash blinds the player too", m_flashBlind > 0.0f);
                    stage = Stage::Expire;
                    stageTime = 0.0;
                }
                break;
            }
            case Stage::Expire: {
                tick(1);
                if (stageTime > m_grenades.spec().smokeLife + 4.0) {
                    // Only this player's own smoke: a bot may have thrown one of
                    // its own in the meantime, and that is not what this is testing.
                    bool playerSmokeLeft = false;
                    for (const Grenade& grenade : m_grenades.grenades()) {
                        if (grenade.fromPlayer && grenade.kind == GrenadeKind::Smoke) {
                            playerSmokeLeft = true;
                        }
                    }
                    check("the player's smoke is gone once its life is up", !playerSmokeLeft);
                    stage = Stage::Done;
                }
                break;
            }
            case Stage::Done:
                break;
        }
    }
    if (stage != Stage::Done) check("the grenade flow finished inside the time limit", false);
    SF_INFO("GRENADEFLOW_RESULT failures=%d elapsed=%.1f", failures, elapsed);
    return failures;
}

void GameApp::applyScriptedInput(double simulatedTime) {
    Input& input = m_window.input();

    // The line-up pass holds the camera still: its screenshots are of the
    // characters, not of the walking tour.
    if (m_characterLineup) {
        input.injectKey(Key::W, false);
        input.injectKey(Key::Space, false);
        input.injectKey(Key::LeftControl, false);
        return;
    }

    // Walk forward from the spawn, up the three steps, across the deck and into
    // the back wall. Timing is in simulated seconds, so the tour behaves the
    // same no matter how fast the frames arrive.
    const bool walking = simulatedTime >= 0.5 && simulatedTime < 4.0;
    input.injectKey(Key::W, walking);

    // Jump while standing on the deck.
    input.injectKey(Key::Space, simulatedTime >= 4.05 && simulatedTime < 4.35);

    // Crouch afterwards.
    input.injectKey(Key::LeftControl, simulatedTime >= 4.7 && simulatedTime < 5.9);

    // Mouse look regression: feed the input layer real cursor positions the way
    // a driver reports them while the cursor is captured, and sweep across the
    // screen. Before the fix this drove the pitch to the bottom clamp.
    if (simulatedTime >= 0.6 && simulatedTime < 1.9) {
        const double sweep = (simulatedTime - 0.6) / 1.3; // 0..1
        // A 120 pixel vertical sweep: at the default sensitivity that is about
        // 36 degrees, enough to prove the view follows the mouse without
        // slamming into the pitch clamp and leaving the tour looking at the sky.
        input.onMouseMove(320.0 + sweep * 400.0, 500.0 + sweep * 120.0);
    }

    // Combat sequence: stand on the firing line and shoot the practice targets.
    if (simulatedTime >= 7.9 && simulatedTime < 8.02) {
        m_player.teleport(glm::vec3(-2.0f, 0.0f, 19.0f), -150.0f, -1.0f);
        m_previousEyePosition = m_player.eyePosition();
        m_previousYawDegrees = -150.0f;
        m_previousPitchDegrees = -1.0f;
    }
    const bool firing = simulatedTime >= 8.2 && simulatedTime < 9.6;
    input.onMouseButton(0, firing);
    if (firing) {
        // Compensate the recoil kick the way a player would, so the tour keeps
        // the target in the sights while holding the trigger.
        m_player.setViewAngles(-153.4f, -4.4f);
        m_previousYawDegrees = -153.4f;
        m_previousPitchDegrees = -4.4f;
    }
    // Verification of the bomb flow on the capture clock: drop it with G,
    // pick it back up with E, then plant it on the site. Everything happens
    // through the same keys a player presses.
    const auto stand = [&](const glm::vec3& feet, float yaw, float pitch) {
        m_player.teleport(feet, yaw, pitch);
        m_previousEyePosition = m_player.eyePosition();
        m_previousYawDegrees = yaw;
        m_previousPitchDegrees = pitch;
    };
    // Wide windows, not single-frame ones: the capture runs at whatever frame
    // rate the software renderer manages, so every step has to survive a long
    // frame. Each window holds the position too, so the shot frames the site.
    if (simulatedTime >= 15.05 && simulatedTime < 15.75) {
        stand(m_bombSites.siteA + glm::vec3(0.6f, 0.0f, 0.6f), 225.0f, -18.0f);
    }
    input.injectKey(Key::G, simulatedTime >= 15.35 && simulatedTime < 15.75);
    if (simulatedTime >= 15.95 && simulatedTime < 16.6) {
        // Step back from the dropped bomb so the shot frames it on the floor.
        stand(m_bombSites.siteA + glm::vec3(2.6f, 0.0f, 2.6f), 225.0f, -22.0f);
    }
    if (simulatedTime >= 16.9 && simulatedTime < 17.9) {
        stand(m_bombPosition + glm::vec3(0.35f, 0.0f, 0.35f), 225.0f, -30.0f);
    }
    input.injectKey(Key::E, simulatedTime >= 17.2 && simulatedTime < 17.9);
    if (simulatedTime >= 18.1 && simulatedTime < 22.6) {
        stand(m_bombSites.siteA + glm::vec3(0.6f, 0.0f, 0.6f), 225.0f, -14.0f);
    }
    input.injectKey(Key::E, simulatedTime >= 18.4 && simulatedTime < 22.6);
    // Verification of the buy menu: open it and buy a rifle during the buy phase.
    input.injectKey(Key::B, simulatedTime >= 2.0 && simulatedTime < 2.03);
    input.injectKey(Key::Digit2, simulatedTime >= 3.4 && simulatedTime < 3.43);
    if (simulatedTime >= 9.9 && simulatedTime < 10.05) {
        input.injectKey(Key::R, true);
    } else {
        input.injectKey(Key::R, false);
    }
}

namespace {

/// One real client on a loopback socket: it sends input and keeps the newest
/// snapshot it received, so a check can ask what this client actually sees.
struct NetCheckClient {
    UdpSocket socket;
    std::uint32_t id = 0;
    std::uint32_t sequence = 0;
    SnapshotMessage latest;
    bool hasLatest = false;
    int snapshots = 0;
    bool hasWelcome = false;

    /// Reads everything waiting and keeps the newest snapshot.
    void pump() {
        char buffer[1024];
        std::string host;
        unsigned short port = 0;
        int received = 0;
        while ((received = socket.receiveFrom(buffer, sizeof(buffer), &host, &port)) > 0) {
            const auto* header = reinterpret_cast<const NetMessageHeader*>(buffer);
            if (header->type == static_cast<std::uint8_t>(NetMessageType::Welcome) &&
                received >= static_cast<int>(sizeof(WelcomeMessage))) {
                id = reinterpret_cast<const WelcomeMessage*>(buffer)->playerIndex;
                hasWelcome = true;
            } else if (header->type == static_cast<std::uint8_t>(NetMessageType::Snapshot) &&
                       received >= static_cast<int>(sizeof(SnapshotMessage))) {
                latest = *reinterpret_cast<const SnapshotMessage*>(buffer);
                hasLatest = true;
                ++snapshots;
            }
        }
    }

    /// The body this client's snapshots say belongs to `who`.
    const NetActor* actor(std::uint32_t who) const {
        for (int i = 0; i < latest.actorCount; ++i) {
            if (latest.actors[i].id == static_cast<std::uint8_t>(who) && latest.actors[i].isPlayer) {
                return &latest.actors[i];
            }
        }
        return nullptr;
    }

    int humanCount() const {
        int count = 0;
        for (int i = 0; i < latest.actorCount; ++i) {
            if (latest.actors[i].isPlayer) ++count;
        }
        return count;
    }
};

} // namespace

int GameApp::runTacticsCheck() {
    // Headless: the Phase 5 behaviours that are about judgement rather than aim,
    // driven through the real match loop on the real map.
    int failures = 0;
    const auto check = [&](const char* what, bool ok) {
        SF_INFO("TACTICS %s: %s", ok ? "PASS" : "FAIL", what);
        if (!ok) ++failures;
    };

    setScreen(Screen::Playing);
    m_cursorCaptured = true;
    const double step = m_fixedClock.step();

    const glm::vec3 stand = m_player.feetPosition();
    glm::vec3 laneNear(0.0f);
    glm::vec3 laneFar(0.0f);
    bool found = false;
    for (int attempt = 0; attempt < 24 && !found; ++attempt) {
        const float yaw = static_cast<float>(attempt) * 15.0f;
        const glm::vec3 forward = viewForward(yaw, 0.0f);
        const glm::vec3 near = m_nav.nearestWalkable(stand + forward * 9.0f);
        const glm::vec3 far = m_nav.nearestWalkable(stand + forward * 19.0f);
        if (glm::length(near - stand) < 6.0f) continue;
        if (glm::length(far - near) < 8.0f) continue;
        RayHit hit;
        const glm::vec3 from = near + glm::vec3(0.0f, 1.5f, 0.0f);
        const glm::vec3 delta = (far + glm::vec3(0.0f, 1.5f, 0.0f)) - from;
        const float distance = glm::length(delta);
        if (m_world.raycast(from, delta / distance, distance, &hit)) continue;
        laneNear = near;
        laneFar = far;
        found = true;
    }
    if (!found) {
        SF_INFO("TACTICS_FAIL no open lane");
        return 1;
    }

    m_bots.clear();
    const float facingYaw = degreesf(std::atan2(laneFar.z - laneNear.z, laneFar.x - laneNear.x));
    Bot hurt;
    hurt.configure(difficultyConfig(Difficulty::Veteran));
    hurt.setTeam(RoundManager::kDefendingTeam);
    hurt.spawn(laneNear, facingYaw);
    Bot enemy;
    enemy.configure(difficultyConfig(Difficulty::Recruit));
    enemy.setTeam(RoundManager::kAttackingTeam);
    enemy.spawn(laneFar, facingYaw + 180.0f);
    m_bots.push_back(hurt);
    m_bots.push_back(enemy);
    m_player.teleport(m_nav.nearestWalkable(stand - glm::vec3(0.0f, 0.0f, 6.0f)), 0.0f, 0.0f);

    double elapsed = 0.0;
    while (m_round.phase() != RoundPhase::Live && elapsed < 20.0) {
        m_playerHealth = 100.0f;
        m_playerAlive = true;
        processInput(step);
        simulate(step);
        elapsed += step;
    }
    check("the round went live with two bots in the lane", m_round.phase() == RoundPhase::Live);

    // --- A badly hurt bot breaks contact -----------------------------------
    m_bots[0].applyDamage(80.0f);
    check("the bot survived the damage", m_bots[0].alive() && m_bots[0].health() <= 25.0f);
    const float before = glm::length(m_bots[0].feetPosition() - m_bots[1].feetPosition());
    const std::size_t smokesBefore = m_grenades.grenades().size();
    bool smokeSeen = false;
    glm::vec3 smokePosition(0.0f);
    bool retreated = false;
    bool firedWhileRetreating = false;
    int shotsBefore = m_botShotsFired;
    float farthest = before;
    for (int i = 0; i < static_cast<int>(6.0 / step); ++i) {
        m_playerHealth = 100.0f;
        m_playerAlive = true;
        processInput(step);
        simulate(step);
        if (!m_bots[0].alive()) break;
        if (m_bots[0].retreating()) {
            retreated = true;
            if (m_botShotsFired > shotsBefore) firedWhileRetreating = true;
        }
        if (m_grenades.grenades().size() > smokesBefore) {
            smokeSeen = true;
            smokePosition = m_grenades.grenades().back().position;
        }
        farthest = std::max(farthest,
                            glm::length(m_bots[0].feetPosition() - m_bots[1].feetPosition()));
    }
    SF_INFO("TACTICS retreat: state %s, distance %.1f -> %.1f m, fired while pulling back %d",
            botStateName(m_bots[0].state()), static_cast<double>(before),
            static_cast<double>(farthest), firedWhileRetreating ? 1 : 0);
    check("a badly hurt bot breaks contact", retreated);
    check("it actually gives ground", farthest > before + 0.5f);

    // Grenade intelligence: it covers its own pull-back instead of walking away
    // in the open, and the smoke goes down on the enemy's side of it.
    SF_INFO("TACTICS smoke: thrown during the pull-back %d, landed at %.1f,%.1f,%.1f",
            smokeSeen ? 1 : 0, smokePosition.x, smokePosition.y, smokePosition.z);
    check("a bot breaking contact throws smoke to cover it", smokeSeen);
    if (smokeSeen) {
        const float toEnemy = glm::length(smokePosition - m_bots[1].feetPosition());
        const float toSelf = glm::length(smokePosition - m_bots[0].feetPosition());
        SF_INFO("TACTICS smoke lands %.1f m from the enemy, %.1f m from the bot", toEnemy, toSelf);
        check("the smoke lands between the bot and the enemy", toEnemy < toSelf);
    }

    // --- A callout gives a blind teammate an angle -------------------------
    Bot blind;
    blind.configure(difficultyConfig(Difficulty::Elite));
    blind.setTeam(RoundManager::kDefendingTeam);
    blind.spawn(m_nav.nearestWalkable(stand + glm::vec3(0.0f, 0.0f, 4.0f)), 180.0f);
    m_bots.push_back(blind);
    const float yawBefore = m_bots[2].yawDegrees();
    bool turned = false;
    for (int i = 0; i < static_cast<int>(2.5 / step); ++i) {
        m_playerHealth = 100.0f;
        m_playerAlive = true;
        processInput(step);
        simulate(step);
        if (std::fabs(m_bots[2].yawDegrees() - yawBefore) > 45.0f) turned = true;
    }
    SF_INFO("TACTICS callout: third bot yaw %.0f -> %.0f, sees the enemy %d",
            static_cast<double>(yawBefore), static_cast<double>(m_bots[2].yawDegrees()),
            m_bots[2].canSeeTarget() ? 1 : 0);
    check("a teammate's callout turns a bot that cannot see", turned);

    // --- Defenders hold the approach, not the plant spot -------------------
    {
        int watching = 0;
        for (const Bot& b : m_bots) {
            if (!b.alive() || b.team() != RoundManager::kDefendingTeam) continue;
            if (!b.hasObjective()) continue;
            const float toA = glm::length(b.feetPosition() - m_bombSites.siteA);
            const float toB = glm::length(b.feetPosition() - m_bombSites.siteB);
            const glm::vec3 site = toA <= toB ? m_bombSites.siteA : m_bombSites.siteB;
            glm::vec3 approach = m_spawnPoint.feetPosition - site;
            approach.y = 0.0f;
            if (glm::length(approach) < 1.0f) continue;
            approach = glm::normalize(approach);
            glm::vec3 toHold = b.objective() - site;
            toHold.y = 0.0f;
            const float fromSite = glm::length(toHold);
            if (fromSite < 3.0f || fromSite > 16.0f) continue;
            if (glm::dot(toHold / fromSite, approach) > 0.3f) ++watching;
        }
        SF_INFO("TACTICS hold: %d defenders standing off their site on the approach side",
                watching);
        check("a defender's objective is the approach to its site, not the site", watching > 0);
    }

    // --- Grenade judgement, not grenade spraying ---------------------------
    {
        Bot thinker;
        thinker.configure(difficultyConfig(Difficulty::Veteran));
        thinker.setTeam(RoundManager::kAttackingTeam);
        thinker.spawn(laneNear, facingYaw);
        thinker.goToObjective(laneFar);
        check("a bot that knows of no enemy wants neither a flash nor a smoke",
              !thinker.wantsFlash(false) && !thinker.wantsSmoke());
        thinker.noteTeammateContact(laneFar, 0.1f);
        check("a callout on the way to the objective earns a flash", thinker.wantsFlash(false));
        check("no flash while a teammate is standing in the burst", !thinker.wantsFlash(true));
        const glm::vec3 backwards =
            m_nav.nearestWalkable(laneNear - glm::normalize(laneFar - laneNear) * 10.0f);
        thinker.goToObjective(backwards);
        check("no flash for an enemy off the route", !thinker.wantsFlash(false));
        thinker.goToObjective(laneFar);

        Bot recruit;
        recruit.configure(difficultyConfig(Difficulty::Recruit));
        recruit.setTeam(RoundManager::kAttackingTeam);
        recruit.spawn(laneNear, facingYaw);
        recruit.goToObjective(laneFar);
        recruit.noteTeammateContact(laneFar, 0.1f);
        check("a recruit has no grenade judgement at all", !recruit.wantsFlash(false));

        if (m_bots[0].canSeeTarget()) {
            check("a bot with the enemy in its sights does not throw a flash at it",
                  !m_bots[0].wantsFlash(false));
        }
    }

    SF_INFO("TACTICS_RESULT failures=%d", failures);
    return failures;
}

int GameApp::runNetCheck() {
    // Two real clients over loopback against the real server loop. Nothing here
    // is a stand-in: the datagrams go through the same socket code the game
    // uses, and the bodies are driven by the same update the match runs.
    int failures = 0;
    const auto check = [&](const char* what, bool ok) {
        SF_INFO("NETCHECK %s: %s", ok ? "PASS" : "FAIL", what);
        if (!ok) ++failures;
    };

    setScreen(Screen::Playing);
    m_cursorCaptured = true;

    std::string error;
    if (!m_net.open(0, &error)) {
        SF_INFO("NETCHECK_FAIL could not open the server socket: %s", error.c_str());
        return 1;
    }
    m_isServer = true;
    m_isClient = false;
    m_netSession.reset();
    m_remotePlayers.clear();
    const unsigned short serverPort = m_net.localPort();
    SF_INFO("NETCHECK server listening on loopback port %u", static_cast<unsigned>(serverPort));

    NetCheckClient a;
    NetCheckClient b;
    if (!a.socket.open(0, &error) || !b.socket.open(0, &error)) {
        SF_INFO("NETCHECK_FAIL could not open a client socket: %s", error.c_str());
        return 1;
    }

    const double step = m_fixedClock.step();

    // The bots are not the subject of this check. They are parked in the corner
    // the bomb-site frame uses to hold defenders back, so nothing they do can be
    // mistaken for a player's damage.
    const glm::vec3 holdingPen = m_nav.nearestWalkable(glm::vec3(-30.0f, 0.0f, 30.0f));
    const auto parkBots = [&]() {
        for (Bot& bot : m_bots) {
            bot.spawn(holdingPen, 0.0f);
        }
    };

    // One turn of the production loop: read the network, then step the world.
    const auto pumpWorld = [&](int ticks) {
        for (int i = 0; i < ticks; ++i) {
            updateNetworking(static_cast<float>(step));
            parkBots();
            m_playerHealth = 100.0f;
            m_playerAlive = true;
            simulate(step);
            a.pump();
            b.pump();
        }
    };

    // Both clients say hello. The server hands out a slot to each and answers.
    HelloMessage hello;
    a.socket.sendTo("127.0.0.1", serverPort, &hello, sizeof(hello));
    b.socket.sendTo("127.0.0.1", serverPort, &hello, sizeof(hello));
    pumpWorld(6);
    a.pump();
    b.pump();
    check("both clients got a welcome", a.hasWelcome && b.hasWelcome);
    check("the two clients have different player ids", a.id != 0 && b.id != 0 && a.id != b.id);
    check("the server holds two players", m_netSession.playerCount() == 2);
    check("the server built a body for each client", m_remotePlayers.size() == 2);
    SF_INFO("NETCHECK ids: client A is player %u, client B is player %u", a.id, b.id);

    // Both clients keep talking while the round counts down. A connected client
    // that says nothing for five seconds is dropped, which is the behaviour the
    // timeout check wants and not what this stretch is testing.
    const auto keepAlive = [&]() {
        InputMessage quietA;
        quietA.sequence = ++a.sequence;
        quietA.yaw = 0.0f;
        a.socket.sendTo("127.0.0.1", serverPort, &quietA, sizeof(quietA));
        InputMessage quietB;
        quietB.sequence = ++b.sequence;
        quietB.yaw = 0.0f;
        b.socket.sendTo("127.0.0.1", serverPort, &quietB, sizeof(quietB));
    };

    // Wait for the round to go live: shots only count while it is.
    int liveTicks = 0;
    while (m_round.phase() != RoundPhase::Live && liveTicks < 4000) {
        keepAlive();
        pumpWorld(1);
        ++liveTicks;
    }
    check("the round reached live with clients connected", m_round.phase() == RoundPhase::Live);

    // Put both clients in one open lane in front of the host, facing each other,
    // so movement and shots have somewhere to happen.
    glm::vec3 laneA(0.0f);
    glm::vec3 laneB(0.0f);
    bool laneFound = false;
    for (int attempt = 0; attempt < 24 && !laneFound; ++attempt) {
        const float yaw = static_cast<float>(attempt) * 15.0f;
        const glm::vec3 forward = viewForward(yaw, 0.0f);
        const glm::vec3 stand = m_player.feetPosition();
        const glm::vec3 candidate = m_nav.nearestWalkable(stand + forward * 9.0f);
        const glm::vec3 far = m_nav.nearestWalkable(stand + forward * 13.0f);
        if (glm::length(candidate - stand) < 6.0f) continue;
        if (glm::length(far - candidate) < 3.0f) continue;
        RayHit hit;
        const glm::vec3 from = candidate + glm::vec3(0.0f, 1.5f, 0.0f);
        const glm::vec3 delta = (far + glm::vec3(0.0f, 1.5f, 0.0f)) - from;
        const float distance = glm::length(delta);
        if (m_world.raycast(from, delta / distance, distance, &hit)) continue;
        laneA = candidate;
        laneB = far;
        laneFound = true;
    }
    if (!laneFound) {
        SF_INFO("NETCHECK_FAIL no open lane for the two clients");
        return 1;
    }

    RemotePlayer* bodyA = nullptr;
    RemotePlayer* bodyB = nullptr;
    for (RemotePlayer& remote : m_remotePlayers) {
        if (remote.id == a.id) bodyA = &remote;
        if (remote.id == b.id) bodyB = &remote;
    }
    if (bodyA == nullptr || bodyB == nullptr) {
        SF_INFO("NETCHECK_FAIL the server lost a client body");
        return 1;
    }
    // A defends, B attacks: opposite teams, so their shots can hurt each other
    // and the host (an attacker) can hurt A.
    bodyA->team = RoundManager::kDefendingTeam;
    bodyB->team = RoundManager::kAttackingTeam;
    const float facingYaw = degreesf(std::atan2(laneB.z - laneA.z, laneB.x - laneA.x));
    bodyA->controller.teleport(laneA, facingYaw, 0.0f);
    bodyB->controller.teleport(laneB, facingYaw + 180.0f, 0.0f);
    bodyA->yaw = facingYaw;
    bodyA->pitch = 0.0f;
    bodyB->yaw = facingYaw + 180.0f;
    bodyB->pitch = 0.0f;
    const glm::vec3 hostFeet = m_player.feetPosition();
    pumpWorld(20);

    // --- Simultaneous movement, each on its own body ------------------------
    // A walks forward along its own facing; B walks sideways to its own right,
    // in the same ticks. Neither may touch the host's body or each other's.
    const glm::vec3 startA = bodyA->controller.feetPosition();
    const glm::vec3 startB = bodyB->controller.feetPosition();
    const glm::vec3 startHost = m_player.feetPosition();
    for (int i = 0; i < 90; ++i) {
        InputMessage inputA;
        inputA.sequence = ++a.sequence;
        inputA.yaw = facingYaw;
        inputA.moveZ = 1.0f;
        inputA.sprint = 1;
        a.socket.sendTo("127.0.0.1", serverPort, &inputA, sizeof(inputA));

        InputMessage inputB;
        inputB.sequence = ++b.sequence;
        inputB.yaw = facingYaw;
        inputB.moveX = 1.0f;
        inputB.sprint = 1;
        b.socket.sendTo("127.0.0.1", serverPort, &inputB, sizeof(inputB));

        updateNetworking(static_cast<float>(step));
        parkBots();
        m_playerHealth = 100.0f;
        m_playerAlive = true;
        simulate(step);
        a.pump();
        b.pump();
    }
    const glm::vec3 movedA = bodyA->controller.feetPosition() - startA;
    const glm::vec3 movedB = bodyB->controller.feetPosition() - startB;
    const float hostDrift = glm::length(m_player.feetPosition() - startHost);
    const glm::vec3 forwardA(std::cos(radiansf(facingYaw)), 0.0f, std::sin(radiansf(facingYaw)));
    const glm::vec3 rightA(-std::sin(radiansf(facingYaw)), 0.0f, std::cos(radiansf(facingYaw)));
    SF_INFO("NETCHECK movement: A %.2f m along its facing, B %.2f m along its right, host drift %.4f m",
            glm::dot(movedA, forwardA), glm::dot(movedB, rightA), hostDrift);
    check("client A moved its own body forward", glm::dot(movedA, forwardA) > 1.0f);
    check("client B moved its own body sideways", glm::dot(movedB, rightA) > 1.0f);
    check("neither client moved the host's body", hostDrift < 0.01f);
    check("client A did not drag client B", glm::length(movedB - rightA * glm::dot(movedB, rightA)) < 0.75f);

    // --- Invalid input is refused ------------------------------------------
    // A stops first: the body is still carrying speed from the walk, and coasting
    // to a halt is not what this check is about.
    for (int i = 0; i < 40; ++i) {
        InputMessage stop;
        stop.sequence = ++a.sequence;
        stop.yaw = facingYaw;
        a.socket.sendTo("127.0.0.1", serverPort, &stop, sizeof(stop));
        keepAlive();
        pumpWorld(1);
    }
    const glm::vec3 beforeBad = bodyA->controller.feetPosition();
    InputMessage nanInput;
    nanInput.sequence = ++a.sequence;
    nanInput.moveZ = std::numeric_limits<float>::quiet_NaN();
    a.socket.sendTo("127.0.0.1", serverPort, &nanInput, sizeof(nanInput));
    InputMessage staleInput;
    staleInput.sequence = 1;
    staleInput.moveZ = 1.0f;
    a.socket.sendTo("127.0.0.1", serverPort, &staleInput, sizeof(staleInput));
    InputMessage wildInput;
    wildInput.sequence = ++a.sequence;
    wildInput.moveX = 900.0f;
    a.socket.sendTo("127.0.0.1", serverPort, &wildInput, sizeof(wildInput));
    pumpWorld(30);
    const float badMove = glm::length(bodyA->controller.feetPosition() - beforeBad);
    SF_INFO("NETCHECK invalid input: body moved %.3f m after a NaN, a stale and an out-of-range packet",
            badMove);
    check("a NaN, a stale and an out-of-range packet moved nothing", badMove < 0.05f);

    // --- Damage travels both ways ------------------------------------------
    // A shoots B. B's health must fall, and both clients must be told.
    const auto aimAt = [](RemotePlayer& shooter, const glm::vec3& target) {
        const glm::vec3 eye = shooter.controller.eyePosition();
        const glm::vec3 delta = target - eye;
        const float flat = std::sqrt(delta.x * delta.x + delta.z * delta.z);
        shooter.yaw = degreesf(std::atan2(delta.z, delta.x));
        shooter.pitch = degreesf(std::atan2(delta.y, flat));
    };
    aimAt(*bodyA, bodyB->controller.eyePosition());
    aimAt(*bodyB, bodyA->controller.eyePosition());
    const float healthABefore = bodyB->health;
    for (int i = 0; i < 90; ++i) {
        InputMessage inputA;
        inputA.sequence = ++a.sequence;
        inputA.yaw = bodyA->yaw;
        inputA.pitch = bodyA->pitch;
        inputA.firing = 1;
        a.socket.sendTo("127.0.0.1", serverPort, &inputA, sizeof(inputA));
        pumpWorld(1);
        if (bodyB->health < healthABefore) break;
    }
    // Let the server finish the burst and put a snapshot on the wire, so the
    // clients' view is what the server decided rather than a stale one.
    for (int i = 0; i < 10; ++i) {
        InputMessage hold;
        hold.sequence = ++a.sequence;
        hold.yaw = bodyA->yaw;
        hold.pitch = bodyA->pitch;
        a.socket.sendTo("127.0.0.1", serverPort, &hold, sizeof(hold));
        keepAlive();
        pumpWorld(1);
    }
    const float healthBAfter = bodyB->health;
    SF_INFO("NETCHECK damage: A's fire took B from %.0f to %.0f health", healthABefore, healthBAfter);
    check("A's shots damaged B on the server", healthBAfter < healthABefore);
    const NetActor* bSeenByA = a.actor(b.id);
    const NetActor* bSeenByB = b.actor(b.id);
    check("client A's snapshot shows B's new health",
          bSeenByA != nullptr && std::fabs(bSeenByA->health - healthBAfter) < 1.5f);
    check("client B's snapshot shows B's own new health",
          bSeenByB != nullptr && std::fabs(bSeenByB->health - healthBAfter) < 1.5f);
    check("each snapshot names the client it was written for", a.latest.yourId == a.id &&
                                                                  b.latest.yourId == b.id);
    check("a client sees both other players in its snapshot", a.humanCount() == 3);

    // The host shoots A: the server takes the damage and both clients hear of it.
    const float healthABeforeHost = bodyA->health;
    const auto aimHostAt = [&](const glm::vec3& point) {
        const glm::vec3 delta = point - m_player.eyePosition();
        const float flat = std::sqrt(delta.x * delta.x + delta.z * delta.z);
        m_player.setViewAngles(degreesf(std::atan2(delta.z, delta.x)),
                               degreesf(std::atan2(delta.y, flat)));
    };
    aimHostAt(bodyA->controller.feetPosition() + glm::vec3(0.0f, 1.05f, 0.0f));
    ShotRequest shot;
    shot.fired = true;
    shot.pellets = 1;
    shot.damage = 25.0f;
    shot.headshotMultiplier = 4.0f;
    shot.range = 100.0f;
    shot.falloffStart = 100.0f;
    shot.falloffEnd = 200.0f;
    shot.falloffMin = 1.0f;
    firePlayerShot(shot);
    pumpWorld(10);
    SF_INFO("NETCHECK host damage: A went from %.0f to %.0f health", healthABeforeHost, bodyA->health);
    check("the host's shot damaged A on the server", bodyA->health < healthABeforeHost);
    const NetActor* aSeenByA = a.actor(a.id);
    check("client A is told it was hit",
          aSeenByA != nullptr && std::fabs(aSeenByA->health - bodyA->health) < 1.5f);

    // --- A client's grenade ------------------------------------------------
    {
        const std::size_t before = m_grenades.grenades().size();
        InputMessage throwSmoke;
        throwSmoke.sequence = ++a.sequence;
        throwSmoke.yaw = bodyA->yaw;
        throwSmoke.pitch = 12.0f;
        throwSmoke.grenade = 1;
        a.socket.sendTo("127.0.0.1", serverPort, &throwSmoke, sizeof(throwSmoke));
        pumpWorld(2);
        SF_INFO("NETCHECK grenade: %zu in the air before, %zu after a client's throw",
                before, m_grenades.grenades().size());
        check("a client's grenade leaves its own hand", m_grenades.grenades().size() > before);
    }

    // --- Death synchronization ---------------------------------------------
    // A is put back on its feet first: the host's shot above was meant to prove
    // damage arrives, not to take A out of the rest of the check.
    bodyA->health = 100.0f;
    bodyA->alive = true;
    aimAt(*bodyA, bodyB->controller.eyePosition());
    for (int i = 0; i < 400 && bodyB->alive; ++i) {
        InputMessage inputA;
        inputA.sequence = ++a.sequence;
        inputA.yaw = bodyA->yaw;
        inputA.pitch = bodyA->pitch;
        inputA.firing = 1;
        a.socket.sendTo("127.0.0.1", serverPort, &inputA, sizeof(inputA));
        InputMessage inputB;
        inputB.sequence = ++b.sequence;
        inputB.yaw = bodyB->yaw;
        b.socket.sendTo("127.0.0.1", serverPort, &inputB, sizeof(inputB));
        pumpWorld(1);
    }
    for (int i = 0; i < 12; ++i) {
        InputMessage hold;
        hold.sequence = ++a.sequence;
        hold.yaw = bodyA->yaw;
        hold.pitch = bodyA->pitch;
        a.socket.sendTo("127.0.0.1", serverPort, &hold, sizeof(hold));
        keepAlive();
        pumpWorld(1);
    }
    check("B died on the server", !bodyB->alive);
    const NetActor* deadSeenByA = a.actor(b.id);
    const NetActor* deadSeenByB = b.actor(b.id);
    check("client A is told B died", deadSeenByA != nullptr && deadSeenByA->alive == 0);
    check("client B is told it died", deadSeenByB != nullptr && deadSeenByB->alive == 0);

    // --- Missing packets ----------------------------------------------------
    // B goes silent for a third of a second. The server must keep running and
    // keep talking to A, and B's body must not teleport anywhere.
    const glm::vec3 bQuiet = bodyB->controller.feetPosition();
    const int snapshotsBefore = a.snapshots;
    const float roundTimeBefore = m_round.timeRemaining();
    for (int i = 0; i < 40; ++i) {
        InputMessage inputA;
        inputA.sequence = ++a.sequence;
        inputA.yaw = facingYaw;
        a.socket.sendTo("127.0.0.1", serverPort, &inputA, sizeof(inputA));
        pumpWorld(1);
    }
    SF_INFO("NETCHECK packet loss: A got %d snapshots while B was silent, round clock %.1f -> %.1f",
            a.snapshots - snapshotsBefore, roundTimeBefore, m_round.timeRemaining());
    check("the server kept sending snapshots while a client was silent",
          a.snapshots - snapshotsBefore >= 5);
    check("the server kept running its clock while a client was silent",
          m_round.timeRemaining() < roundTimeBefore);
    check("the silent client's body stayed where it was",
          glm::length(bodyB->controller.feetPosition() - bQuiet) < 0.5f);
    check("a silent client is not dropped before the timeout", m_netSession.playerCount() == 2);

    // --- Delayed packets ----------------------------------------------------
    // A packet that arrives out of order must not undo a newer one.
    InputMessage newer;
    newer.sequence = a.sequence + 5;
    newer.yaw = facingYaw;
    newer.moveZ = 1.0f;
    a.socket.sendTo("127.0.0.1", serverPort, &newer, sizeof(newer));
    pumpWorld(4);
    a.sequence = newer.sequence;
    InputMessage older = newer;
    older.sequence = newer.sequence - 2;
    older.moveX = 1.0f;
    older.moveZ = 0.0f;
    const glm::vec3 beforeLate = bodyA->controller.feetPosition();
    a.socket.sendTo("127.0.0.1", serverPort, &older, sizeof(older));
    pumpWorld(4);
    check("a late packet did not move the body the newer one had already moved",
          glm::length(bodyA->controller.feetPosition() - beforeLate) < 1.0f);

    // --- Clean disconnect ---------------------------------------------------
    NetMessageHeader bye;
    bye.type = static_cast<std::uint8_t>(NetMessageType::Bye);
    b.socket.sendTo("127.0.0.1", serverPort, &bye, sizeof(bye));
    pumpWorld(12);
    check("the server dropped the client that said goodbye", m_netSession.playerCount() == 1);
    check("the departed client's body is gone", m_remotePlayers.size() == 1);
    const NetActor* goneFromA = a.actor(b.id);
    check("client A no longer sees the departed player", goneFromA == nullptr);

    // --- Timeout ------------------------------------------------------------
    // A goes silent for longer than the timeout and is dropped without a word.
    for (int i = 0; i < 700 && m_netSession.playerCount() > 0; ++i) {
        updateNetworking(static_cast<float>(step));
        a.pump();
    }
    SF_INFO("NETCHECK timeout: %d players left after %.1f s of silence", m_netSession.playerCount(),
            static_cast<double>(step) * 700.0);
    check("a silent client is dropped after the timeout", m_netSession.playerCount() == 0);

    // --- A connected player plants and defuses ------------------------------
    // A fresh connection, because the timeout above took the last one. This is
    // the round's own state machine driven by a client's use key, not a second
    // copy of it.
    a.hasWelcome = false;
    a.socket.sendTo("127.0.0.1", serverPort, &hello, sizeof(hello));
    pumpWorld(6);
    a.pump();
    RemotePlayer* planter = nullptr;
    for (RemotePlayer& remote : m_remotePlayers) {
        if (remote.id == a.id) planter = &remote;
    }
    check("a reconnecting client gets a body of its own", planter != nullptr);
    if (planter != nullptr) {
        planter->team = RoundManager::kAttackingTeam;
        if (m_round.bomb() == BombState::Carried) m_round.dropBomb();
        m_bombPosition = m_nav.nearestWalkable(m_bombSites.siteA);
        m_bombCarrier = -2;
        m_bombPlayerCarrier = 0;
        m_pickupCooldown = 0.0f;
        placeBombVisual(true);
        planter->controller.teleport(m_bombPosition, 0.0f, 0.0f);

        int ticks = 0;
        while (m_bombPlayerCarrier == 0 && ticks < 300) {
            InputMessage use;
            use.sequence = ++a.sequence;
            use.use = 1;
            a.socket.sendTo("127.0.0.1", serverPort, &use, sizeof(use));
            pumpWorld(1);
            ++ticks;
        }
        check("a connected player picked the bomb up", m_bombPlayerCarrier == static_cast<int>(a.id));

        ticks = 0;
        while (m_round.bomb() != BombState::Planted && ticks < 900) {
            InputMessage use;
            use.sequence = ++a.sequence;
            use.use = 1;
            use.yaw = 0.0f;
            a.socket.sendTo("127.0.0.1", serverPort, &use, sizeof(use));
            pumpWorld(1);
            ++ticks;
        }
        const float plantDistance = glm::length(m_bombPosition - m_bombSites.siteA);
        SF_INFO("NETCHECK plant: bomb %s after %.1f s, %.2f m from site A",
                m_round.bomb() == BombState::Planted ? "planted" : "not planted",
                static_cast<double>(ticks) * step, plantDistance);
        check("a connected player planted the bomb", m_round.bomb() == BombState::Planted);
        check("it went down at the site the player stood on", plantDistance <= 2.6f);

        // The same client, now a defender, defuses it.
        planter->team = RoundManager::kDefendingTeam;
        planter->controller.teleport(m_bombPosition, 0.0f, 0.0f);
        ticks = 0;
        while (m_round.bomb() == BombState::Planted && ticks < 900) {
            InputMessage use;
            use.sequence = ++a.sequence;
            use.use = 1;
            a.socket.sendTo("127.0.0.1", serverPort, &use, sizeof(use));
            pumpWorld(1);
            ++ticks;
        }
        SF_INFO("NETCHECK defuse: bomb state %d after %.1f s, round %s (%s)",
                static_cast<int>(m_round.bomb()), static_cast<double>(ticks) * step,
                roundPhaseName(m_round.phase()), roundEndReasonName(m_round.lastReason()));
        check("a connected player defused the bomb",
              m_round.bomb() == BombState::Defused ||
                  (m_round.phase() == RoundPhase::Ended &&
                   m_round.lastReason() == RoundEndReason::BombDefuse));
    }

    a.socket.close();
    b.socket.close();
    m_net.close();
    SF_INFO("NETCHECK_RESULT failures=%d", failures);
    return failures;
}

int GameApp::run(const AppOptions& options) {
    if (!initialize(options)) {
        shutdown();
        return 1;
    }

    if (options.captureWeapons) {
        setScreen(Screen::Playing);
        bool okay = true;
        for (const char* id : {"rifle", "pistol", "shotgun", "sniper", "knife", "smg", "machinegun"}) {
            m_arsenal.equipById(id);
            drawFrame();
            okay = captureScreenshot(id) && okay;
        }
        shutdown();
        return okay ? 0 : 1;
    }

    if (options.benchmarkFiveVsFive) {
        if (m_bots.size() != kMaxMatchBots || m_allyCount != 4 || !m_useImportedCharacter) {
            SF_ERROR("5v5 benchmark requires four allies, five defenders and the imported soldier");
            shutdown();
            return 1;
        }
        for (const Bot& bot : m_bots) {
            if (m_world.deepestPenetration(bot.feetPosition(), bot.capsule()) > 0.01f) {
                SF_ERROR("5v5 benchmark: a spawn overlaps the map");
                shutdown();
                return 1;
            }
        }
        startMatch();
        m_cursorCaptured = true;
        const double step = m_fixedClock.step();
        constexpr std::size_t frames = 60, warmup = 12;
        constexpr double captureFrom = 20.0;
        for (double t = 0; t < captureFrom; t += step) {
            if (kCombatEnabled) m_lines.beginFrame();
            processInput(step);
            simulate(step);
        }
        // The scripted player is placed on the same A Short approach used in
        // the route check, then live AI and actual collision run unmodified.
        const glm::vec3 fight{14.5f, 0.0f, 12.0f};
        m_player.teleport(fight, -68.0f, -3.0f);
        m_previousEyePosition = m_player.eyePosition();
        m_previousYawDegrees = -68.0f;
        m_previousPitchDegrees = -3.0f;
        std::vector<double> fullTimes, cpuTimes;
        std::vector<double> simTimes, poseTimes, aiTimes, renderTimes, otherTimes;
        std::size_t armedSamples = 0;
        std::vector<int> triangleCounts;
        std::size_t liveSamples = 0;
        int peakDraws = 0, peakShadows = 0;
        for (std::size_t frame = 0; frame < frames + warmup; ++frame) {
            m_profSimMs = 0.0;
            m_profPoseMs = 0.0;
            m_profAiMs = 0.0;
            m_profRenderMs = 0.0;
            const auto begin = std::chrono::steady_clock::now();
            m_lines.beginFrame();
            for (int tick = 0; tick < 2; ++tick) {
                processInput(step);
                simulate(step);
            }
            applyCameraInterpolation(1.0);
            drawFrame();
            const auto submitted = std::chrono::steady_clock::now();
            glFinish(); // Includes the completed render, not just command submission.
            m_window.swapBuffers();
            const auto end = std::chrono::steady_clock::now();
            if (frame < warmup) continue;
            fullTimes.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
            const double cpuFrameMs =
                std::chrono::duration<double, std::milli>(submitted - begin).count();
            cpuTimes.push_back(cpuFrameMs);
            // Five numbers: simulation tick, pose and skinning, AI and combat,
            // render submission, and whatever is left of the frame's CPU time.
            const double poseMs = m_profPoseMs;
            const double aiMs = std::max(0.0, m_profAiMs - m_profPoseMs);
            const double simMs = std::max(0.0, m_profSimMs - m_profAiMs);
            const double renderMs = m_profRenderMs;
            simTimes.push_back(simMs);
            poseTimes.push_back(poseMs);
            aiTimes.push_back(aiMs);
            renderTimes.push_back(renderMs);
            otherTimes.push_back(std::max(0.0, cpuFrameMs - m_profSimMs - renderMs));
            triangleCounts.push_back(m_stats.triangles());
            bool armed = m_playerAlive;
            for (const auto& instance : m_botCharacters)
                armed = armed && instance.weapon != kInvalidEntity && m_scene.entity(instance.weapon).renderer.visible;
            armedSamples += armed;
            if (frame == frames + warmup - 1 && !m_options.screenshotDirectory.empty()) captureScreenshot("benchmark-5v5-low");
            peakDraws = std::max(peakDraws, m_stats.drawCalls());
            peakShadows = std::max(peakShadows, m_stats.shadowDrawCalls());
            liveSamples += (m_round.phase() == RoundPhase::Live);
        }
        std::sort(fullTimes.begin(), fullTimes.end());
        std::sort(cpuTimes.begin(), cpuTimes.end());
        std::sort(triangleCounts.begin(), triangleCounts.end());
        for (std::vector<double>* series :
             {&simTimes, &poseTimes, &aiTimes, &renderTimes, &otherTimes}) {
            std::sort(series->begin(), series->end());
        }
        const double median = fullTimes[frames / 2];
        const double p95 = fullTimes[(frames * 95 + 99) / 100 - 1];
        SF_INFO("BENCHMARK_5V5 preset=%s res=%dx%d sampled=%zu live=%zu all_armed=%zu attackers=5 defenders=5 cpu_submit_p50=%.3f cpu_submit_p95=%.3f ms_p50=%.3f ms_p95=%.3f tris_p50=%d tris_max=%d draws_max=%d shadow_draws_max=%d shadow_culled=%d draws_world=%d draws_chars=%d draws_view=%d draws_smoke=%d prof_sim=%.3f prof_pose=%.3f prof_ai=%.3f prof_render=%.3f prof_other=%.3f",
                m_renderer.preset().name.c_str(), m_window.width(), m_window.height(), frames, liveSamples, armedSamples,
                cpuTimes[frames / 2], cpuTimes[(frames * 95 + 99) / 100 - 1], median, p95, triangleCounts[frames / 2], triangleCounts.back(), peakDraws, peakShadows, m_stats.shadowCulled(),
                m_stats.worldDraws(), m_stats.characterDraws(), m_stats.viewModelDraws(), m_stats.smokeDraws(),
                simTimes[frames / 2], poseTimes[frames / 2], aiTimes[frames / 2],
                renderTimes[frames / 2], otherTimes[frames / 2]);
        shutdown();
        return liveSamples == frames && armedSamples == frames ? 0 : 1;
    }

    if (options.walkRoute == "bot-check") {
        int failed = 0;
        const glm::vec3 starts[] = {m_spawnPoint.feetPosition, {0, 0, -26}};
        const glm::vec3 goals[] = {m_bombSites.siteA, m_bombSites.siteB, {3.8f, 2.4f, -8.5f}};
        const char* names[] = {"A", "B", "Catwalk"};
        for (int team = 0; team < 2; ++team) {
            for (int site = 0; site < 3; ++site) {
                Bot bot;
                bot.spawn(starts[team], 0.0f);
                bot.setTeam(team);
                bot.investigate(goals[site]);
                const std::vector<ActorView> actors;
                int tick = 0;
                while (tick < 3600 && glm::length(bot.feetPosition() - goals[site]) > 1.5f) {
                    bot.update(1.0f / 120.0f, m_nav, m_world, actors, -1, nullptr);
                    ++tick;
                }
                const bool pass = glm::length(bot.feetPosition() - goals[site]) <= 1.5f;
                failed += !pass;
                SF_INFO("BOT_ROUTE %s to %s %s %.2fs at %.2f %.2f %.2f", team == 0 ? "Attack" : "Defend",
                        names[site], pass ? "PASS" : "FAIL", tick / 120.0,
                        double(bot.feetPosition().x), double(bot.feetPosition().y), double(bot.feetPosition().z));
            }
        }
        shutdown();
        return failed ? 1 : 0;
    }

    if (!options.walkRoute.empty()) {
        // Routes as a player walks them, in world metres, from the design doc.
        struct Route {
            const char* name;
            std::vector<glm::vec3> points;
        };
        const std::vector<Route> routes = {
            {"tour", {{0,0,26}, {11,0,24}, {14,0,20}, {14.3f,0,16}, {14.5f,0,12}, {16,0,8}, {17,0,5},
                      {12,0,2}, {7,0,0}, {0,0,0}, {-10.1f,0,0}, {-10.1f,0,-3}, {-10.1f,0,-14}, {-13,0,-14}, {-18,0,-14}, {-17.6f,0,-18}, {-17.6f,0,-21.3f}, {10.7f,0,-21.4f}, {10.7f,0,-24.5f}, {0,0,-26}}},
            {"Catwalk", {{0,0,26}, {11,0,24}, {14,0,20}, {10,0,15}, {2,0,13}, {0,0,9},
                         {0,0,0}, {3.8f,0,0}, {3.8f,2.4f,-8.5f}}},
            {"A-short", {{0, 0, 26}, {11, 0, 24}, {14, 0, 20}, {14.3f, 0, 16}, {14.5f, 0, 12},
                         {16, 0, 8}, {17, 0, 5}}},
            {"A-mid", {{0, 0, 26}, {11, 0, 24}, {14, 0, 20}, {10, 0, 15}, {2, 0, 13}, {0, 0, 9},
                       {0, 0, 0}, {7, 0, 0}, {12, 0, 2}, {17, 0, 5}}},
            {"B-long", {{0, 0, 26}, {-13, 0, 24}, {-18, 0, 20}, {-20, 0, 16}, {-20, 0, 6},
                        {-20, 0, -3}, {-18, 0, -9}, {-18, 0, -14}}},
            {"B-tunnel", {{0, 0, 26}, {11, 0, 24}, {14, 0, 20}, {10, 0, 15}, {2, 0, 13}, {0, 0, 9},
                          {0, 0, 0}, {-10.1f, 0, 0}, {-10.1f, 0, -3}, {-10.1f, 0, -14},
                          {-13, 0, -14}, {-18, 0, -14}}},
            {"CT-A", {{0, 0, -26}, {11, 0, -24.5f}, {17.6f, 0, -9}, {17.6f, 0, -2}, {17.6f, 0, 2},
                      {17, 0, 5}}},
            {"CT-B", {{0, 0, -26}, {10.7f, 0, -24.5f}, {10.7f, 0, -21.4f}, {-17.6f, 0, -21.3f}, {-17.6f, 0, -18}, {-18, 0, -14}}},
        };
        for (const Route& route : routes) {
            if (options.walkRoute == route.name) {
                m_walkWaypoints = route.points;
                m_walkRouteName = route.name;
                // The defender routes start from the other end of the map.
                if (std::string(route.name).rfind("CT-", 0) == 0) {
                    m_player.teleport(glm::vec3(0.0f, 0.0f, -26.0f), -2.0f, 0.0f);
                }
                SF_INFO("WALK_ROUTE_START route=%s waypoints=%zu", m_walkRouteName.c_str(),
                        m_walkWaypoints.size());
                break;
            }
        }
        if (m_walkWaypoints.empty()) {
            SF_WARN("Unknown walk route '%s'", options.walkRoute.c_str());
            shutdown();
            return 1;
        }
        // Headless: the real simulation with no drawing, so a 45 m walk takes
        // milliseconds and the number is the movement code's own.
        m_cursorCaptured = true;
        setScreen(Screen::Playing);
        const double step = m_fixedClock.step();
        const bool capture = options.captureFrames > 0;
        const char* startText = std::getenv("SF_FRAME_START");
        const int startFrame = startText ? std::max(0, std::atoi(startText)) : 0;
        if (capture) {
            const QualityPreset* preset = qualityPresetByName(options.qualityPreset);
            if (preset) adoptPreset(*preset);
            applyCameraInterpolation(1.0);
            drawFrame();
            if (startFrame == 0 && !captureScreenshot("walk")) { shutdown(); return 1; }
            if (startFrame == 0 && options.captureFrames == 1) { shutdown(); return 0; }
        }
        double elapsed = 0.0;
        const int firstFrame = std::max(1, startFrame);
        m_captureIndex = firstFrame;
        const double cadence = 1.0 / 30.0;
        double nextCapture = firstFrame * cadence;
        while (m_running && elapsed < 73.0) {
            processInput(step);
            simulate(step);
            elapsed += step;
            if (capture && elapsed + 1e-5 >= nextCapture && m_captureIndex < options.captureFrames) {
                applyCameraInterpolation(1.0);
                drawFrame();
                if (!captureScreenshot("walk")) { shutdown(); return 1; }
                nextCapture += cadence;
            }
            if (m_walkFinished) break;
        }
        shutdown();
        return m_walkIndex >= m_walkWaypoints.size() ? 0 : 1;
    }

    if (!options.screenshotScreen.empty()) {
        if (options.screenshotScreen == "settings") setScreen(Screen::Settings);
        else if (options.screenshotScreen == "controls") setScreen(Screen::Controls);
        else if (options.screenshotScreen == "paused") setScreen(Screen::Paused);
        else if (options.screenshotScreen == "buy") {
            // The buy menu lives over the match, so this frame is the real one.
            setScreen(Screen::Playing);
            m_buyMenuOpen = true;
            m_buyIndex = 1;
        } else if (options.screenshotScreen == "pickup" ||
                   options.screenshotScreen == "pickup-far" ||
                   options.screenshotScreen == "pickup-distant") {
            // A weapon on the floor: close enough to take, and across the lane
            // far enough that only its shape can tell him what it is.
            const bool far = options.screenshotScreen != "pickup";
            setScreen(Screen::Playing);
            m_cursorCaptured = true;
            const double step = m_fixedClock.step();
            double elapsed = 0.0;
            while (m_running && elapsed < 20.0 && m_round.phase() != RoundPhase::Live) {
                processInput(step);
                simulate(step);
                elapsed += step;
            }
            const float distance = options.screenshotScreen == "pickup-distant" ? 15.0f
                                   : (far ? 7.0f : 2.6f);
            const float pitch = options.screenshotScreen == "pickup-distant" ? -11.0f
                                : (far ? -13.0f : -22.0f);
            m_player.setViewAngles(m_player.yaw(), pitch);
            const glm::vec3 forward = viewForward(m_player.yaw(), m_player.pitch());
            glm::vec3 flat(forward.x, 0.0f, forward.z);
            if (glm::length(flat) < 1e-3f) flat = glm::vec3(0.0f, 0.0f, 1.0f);
            flat = glm::normalize(flat);
            dropWeapon("sniper", m_nav.nearestWalkable(m_player.feetPosition() + flat * distance),
                       8);
            // Let the highlight reach a bright part of its pulse, which is what
            // the eye actually catches.
            for (int i = 0; i < 14; ++i) {
                processInput(step);
                simulate(step);
            }
        } else if (options.screenshotScreen == "smoke" ||
                   options.screenshotScreen == "flash") {
            // A real canister, thrown by the real throw path and captured once it
            // has gone off, so the frame is the game and not a mock-up.
            setScreen(Screen::Playing);
            m_cursorCaptured = true;
            const bool wantFlash = options.screenshotScreen == "flash";
            m_smokeGrenades = wantFlash ? 0 : 1;
            m_flashGrenades = wantFlash ? 1 : 0;
            const double step = m_fixedClock.step();
            double elapsed = 0.0;
            while (m_running && elapsed < 20.0 && m_round.phase() != RoundPhase::Live) {
                processInput(step);
                simulate(step);
                elapsed += step;
            }
            // Face the open lane from the spawn, so the frame shows the grenade
            // going off in the open instead of behind a corner.
            {
                const glm::vec3 stand = m_player.feetPosition();
                for (int attempt = 0; attempt < 12; ++attempt) {
                    const float yaw = static_cast<float>(attempt) * 30.0f;
                    const glm::vec3 forward = viewForward(yaw, -6.0f);
                    const glm::vec3 probe = stand + glm::vec3(0.0f, 1.62f, 0.0f) + forward * 11.0f;
                    const glm::vec3 snapped =
                        m_nav.nearestWalkable(glm::vec3(probe.x, stand.y, probe.z));
                    if (glm::length(snapped - glm::vec3(probe.x, stand.y, probe.z)) > 1.2f) continue;
                    const glm::vec3 eye = stand + glm::vec3(0.0f, 1.62f, 0.0f);
                    const glm::vec3 target = snapped + glm::vec3(0.0f, 1.2f, 0.0f);
                    const glm::vec3 toTarget = target - eye;
                    const float distance = glm::length(toTarget);
                    RayHit hit;
                    if (m_world.raycast(eye, toTarget / distance, distance, &hit) && hit.hit) continue;
                    m_player.teleport(stand, yaw, -6.0f);
                    m_previousEyePosition = m_player.eyePosition();
                    m_previousYawDegrees = m_player.yaw();
                    m_previousPitchDegrees = m_player.pitch();
                    break;
                }
            }
            throwGrenade(wantFlash ? GrenadeKind::Flash : GrenadeKind::Smoke);
            // The flash frame is taken just after the burst goes off, which is
            // the moment the screen whites out.
            const double settle = wantFlash ? 2.02 : 3.9;
            for (double t = 0.0; t < settle; t += step) {
                processInput(step);
                simulate(step);
            }
        } else if (options.screenshotScreen == "hud") {
            // The playing screen with the debug HUD on. This is the frame that
            // names the build, so a screenshot can always be traced to a version.
            setScreen(Screen::Playing);
            m_cursorCaptured = true;
            m_showDebugOverlay = true;
            const double step = m_fixedClock.step();
            double elapsed = 0.0;
            while (m_running && elapsed < 20.0 && m_round.phase() != RoundPhase::Live) {
                processInput(step);
                simulate(step);
                elapsed += step;
            }
            for (int i = 0; i < 45; ++i) {
                processInput(step);
                simulate(step);
            }
        } else if (options.screenshotScreen == "bombsite") {
            // Play the attacking side until the bomb is down, then capture where it
            // went: the frame that shows the plan working.
            setScreen(Screen::Playing);
            m_cursorCaptured = true;
            const double step = m_fixedClock.step();
            // The defenders are held back until the bomb is down, then let go, so
            // the frame shows the site being answered instead of a firefight the
            // carrier lost on the way. Staged the same way the pickup frames are.
            const glm::vec3 holdingPen = m_nav.nearestWalkable(glm::vec3(-30.0f, 0.0f, 30.0f));
            const auto pinDefenders = [&]() {
                for (Bot& bot : m_bots) {
                    if (bot.team() != RoundManager::kDefendingTeam) continue;
                    bot.spawn(holdingPen, 0.0f);
                    bot.setTeam(RoundManager::kDefendingTeam);
                }
            };
            // Hand the bomb to an attacking bot: the frame is about the attacking
            // side's plan, and the player standing still with the bomb would never
            // plant it.
            for (std::size_t i = 0; i < m_bots.size(); ++i) {
                if (m_bots[i].team() == RoundManager::kAttackingTeam) {
                    m_bombCarrier = static_cast<int>(i);
                    break;
                }
            }
            double elapsed = 0.0;
            while (m_running && elapsed < 90.0 && m_round.bomb() != BombState::Planted) {
                m_playerHealth = 100.0f;
                m_playerAlive = true;
                pinDefenders();
                processInput(step);
                simulate(step);
                elapsed += step;
                if (m_round.phase() == RoundPhase::Ended) break;
            }
            // The frame is the plant itself: the banner, the site and the clock.
            // The plan that chose the site is in the log line above it.
            SF_INFO("BOMBSITE frame: planted at %.1f,%.1f,%.1f plan site %s (A %.2f, B %.2f)",
                    m_bombPosition.x, m_bombPosition.y, m_bombPosition.z,
                    m_bombPlan.site == 0 ? "A" : "B", m_bombPlan.scoreA.total,
                    m_bombPlan.scoreB.total);
        } else if (options.screenshotScreen == "matchover") {
            // A finished match, not an empty one: the panel shows the score, the
            // outcome and the rounds played, so play the match out first.
            m_cursorCaptured = true;
            setScreen(Screen::Playing);
            const double step = m_fixedClock.step();
            double elapsed = 0.0;
            while (m_running && elapsed < 2400.0 && !m_round.matchOver()) {
                applyScriptedInput(elapsed);
                processInput(step);
                simulate(step);
                elapsed += step;
            }
            setScreen(Screen::MatchOver);
        } else setScreen(Screen::MainMenu);
        for (int frame = 0; frame < 4; ++frame) {
            processInput(1.0f / 60.0f);
            drawFrame();
        }
        captureScreenshot(options.screenshotScreen.c_str());
        shutdown();
        return 0;
    }

    if (options.checkKeys) {
        const int failures = runKeyChecks();
        shutdown();
        return failures == 0 ? 0 : 1;
    }

    if (options.duelCheck) {
        const int failures = runDuelCheck(20.0);
        shutdown();
        return failures == 0 ? 0 : 1;
    }

    if (options.combatCheck) {
        const int failures = runCombatCheck();
        shutdown();
        return failures == 0 ? 0 : 1;
    }

    if (options.bombSiteCheck) {
        const int failures = runBombSiteCheck(150.0);
        shutdown();
        return failures == 0 ? 0 : 1;
    }

    if (options.tacticsCheck) {
        const int failures = runTacticsCheck();
        shutdown();
        return failures == 0 ? 0 : 1;
    }

    if (options.netCheck) {
        const int failures = runNetCheck();
        shutdown();
        return failures == 0 ? 0 : 1;
    }

    constexpr double kNetPredictFrameSeconds = 1.0 / 60.0;
    if (options.netPredictSeconds > 0.0) {
        // Client-side prediction measured from outside: walk forward, and compare
        // where this machine put its own body against where the server says it is.
        m_cursorCaptured = true;
        setScreen(Screen::Playing);
        m_lastFrameSeconds = nowSeconds();
        const double start = m_lastFrameSeconds;
        while (m_running && nowSeconds() - start < options.netPredictSeconds) {
            m_window.pollEvents();
            m_window.input().injectKey(Key::W, true);
            const double now = nowSeconds();
            double frameDelta = now - m_lastFrameSeconds;
            m_lastFrameSeconds = now;
            if (frameDelta <= 0.0) frameDelta = 1.0 / 60.0;
            if (frameDelta > 0.25) frameDelta = 0.25;   // a stalled frame must not teleport anyone
            updateNetworking(frameDelta);
            const int steps = m_fixedClock.advance(frameDelta);
            if (steps > 0) predictLocalFrame(static_cast<float>(steps) * m_fixedClock.step());
            applyCameraInterpolation(m_fixedClock.alpha());
            ++m_framesRendered;
            // A real client is paced by its renderer. Without a cap this loop runs
            // thousands of times a second and the measurement means nothing.
            const double frameSeconds = nowSeconds() - m_lastFrameSeconds;
            if (frameSeconds < kNetPredictFrameSeconds) {
                const double wait = kNetPredictFrameSeconds - frameSeconds;
                std::this_thread::sleep_for(std::chrono::duration<double>(wait));
            }
        }

        // How far this client's own body is from the server's latest word on it.
        SnapshotMessage newest;
        float gap = -1.0f;
        if (m_snapshots.latest(&newest)) {
            for (int i = 0; i < newest.actorCount; ++i) {
                if (newest.actors[i].id != newest.yourId || newest.actors[i].isPlayer == 0) continue;
                gap = glm::length(m_player.feetPosition() -
                                  glm::vec3(newest.actors[i].x, newest.actors[i].y,
                                            newest.actors[i].z));
            }
        }
        SF_INFO("NETPRED_OK seconds=%.1f predicted_move=%.2f replay_error=%.3f snaps=%d "
                "pending=%zu server_gap=%.2f snapshots=%d first_placement=%.2f",
                options.netPredictSeconds, m_predictedTravel, m_maxReplayError, m_clientSnaps,
                m_pendingInputs.size(), gap, m_snapshotsReceived, m_firstPlacementGap);
        shutdown();
        return 0;
    }

    if (options.pickupFlow) {
        const int failures = runPickupFlow(200.0);
        shutdown();
        return failures == 0 ? 0 : 1;
    }

    if (options.audioProbe) {
        const int failures = runAudioProbe();
        shutdown();
        return failures == 0 ? 0 : 1;
    }

    if (options.grenadeFlow) {
        const int failures = runGrenadeFlow(400.0);
        shutdown();
        return failures == 0 ? 0 : 1;
    }

    if (options.bombFlow) {
        const int failures = runBombFlow(2400.0);
        shutdown();
        return failures == 0 ? 0 : 1;
    }

    if (options.simulateMatchSeconds > 0.0) {
        // Acceptance run: the real simulation, no rendering, so a whole match
        // takes seconds. The player is scripted to walk to the site, plant, and
        // otherwise stand still; the bots play normally.
        m_cursorCaptured = true;
        setScreen(Screen::Playing);   // the match simulation runs in play, not in a menu
        const double step = m_fixedClock.step();
        int roundsSeen = 0;
        int lastRound = m_round.roundNumber();
        RoundPhase lastPhase = m_round.phase();
        double elapsed = 0.0;
        // The script plays one round's worth of moves. Restarting it every round is
        // the difference between measuring the mode and measuring the first round
        // and then standing still with the bomb for the rest of the match.
        double roundStart = 0.0;
        while (m_running && elapsed < options.simulateMatchSeconds && !m_round.matchOver()) {
            applyScriptedInput(elapsed - roundStart);
            processInput(step);
            simulate(step);
            elapsed += step;
            if (m_round.roundNumber() != lastRound) {
                ++roundsSeen;
                lastRound = m_round.roundNumber();
                roundStart = elapsed;
            }
            lastPhase = m_round.phase();
        }
        int retreatShots = 0;
        for (const Bot& bot : m_bots) retreatShots += bot.shotsWhileRetreating();
        SF_INFO("BOTFIRE difficulty=%s shots=%d retreatShots=%d onPlayer=%d damageToPlayer=%.0f "
                "accuracy=%.1f%%",
                difficultyName(m_difficulty), m_botShotsFired, retreatShots, m_botShotsOnPlayer,
                m_botDamageToPlayer,
                m_botShotsFired > 0 ? 100.0f * m_botShotsOnPlayer / m_botShotsFired : 0.0f);
        SF_INFO("MATCH_CHECK_OK simulated=%.1fs rounds=%d score=%d-%d phase=%s last_reason=%s wallet=%d "
                "player_alive=%d max_penetration=%.5f sounds_played=%d",
                elapsed, roundsSeen, m_round.playerScore(), m_round.opponentScore(),
                roundPhaseName(lastPhase), roundEndReasonName(m_round.lastReason()), m_playerMoney,
                m_playerAlive ? 1 : 0, m_maxPenetration, m_audio.playsStarted());
        shutdown();
        return 0;
    }

    const bool scripted = options.captureFrames > 0;
    m_captureActive = scripted;
    // A networked match starts in play: the menu freezes the world, and while it
    // is up this build does not read the socket at all, so a hosted match would
    // never accept a connection and a joining client would never hear back.
    setScreen(scripted || options.serverPort != 0 || !options.connectHost.empty()
                  ? Screen::Playing
                  : Screen::MainMenu);
    if (scripted) {
        // The scripted tour has no window manager, so treat the mouse as
        // captured and drive the trigger directly.
        m_cursorCaptured = true;
    }

    // The tour only chooses the view direction for each capture so the shot
    // shows the level; position, state and collision numbers come from the
    // running simulation.
    CaptureShot shots[] = {
        {0.40, "01-standing", -1, 9999.0f, 9999.0f, false},
        {1.85, "01b-mouse-sweep", -1, 9999.0f, 9999.0f, false},
        {2.20, "02-climbed-steps", -1, 9999.0f, 9999.0f, false},
        {3.90, "03-blocked-by-wall", -1, 9999.0f, 9999.0f, false},
        {4.25, "04-jumping", -1, 40.0f, -10.0f, false},
        {5.70, "05-crouched", -1, 130.0f, -6.0f, false},
        {6.40, "06-preset-low", 0, 150.0f, -12.0f, false},
        {7.10, "07-preset-high", 2, 150.0f, -12.0f, false},
        {8.60, "08-firing", -1, 9999.0f, 9999.0f, false, true},
        {9.60, "09-kill-feed", -1, 9999.0f, 9999.0f, false, true},
        {10.60, "10-reload", -1, 9999.0f, 9999.0f, false, true},
        // Close-up checks for the two reported visual defects: a barrel at
        // arm's length (cylinder shell and its shadow) and the container wall
        // at the spot and angle the player photographed.
        {11.70, "11-barrel-closeup", -1, 180.0f, -14.0f, false, false, true,
         glm::vec3(-14.6f, 0.0f, -9.0f)},
        {12.70, "12-wall-closeup", -1, 120.0f, -6.0f, false, false, true,
         glm::vec3(21.0f, 0.0f, -16.0f)},
        {13.90, "13-bot-engagement", -1, 0.0f, -4.0f, false, false, true,
         glm::vec3(11.0f, 0.0f, -14.0f), true},
        // Two seconds later, with the bots having closed the distance, so the
        // verification shot shows an enemy rather than a dot on the horizon.
        {16.20, "14-bot-closing", -1, 0.0f, -4.0f, false, false, false, glm::vec3(0.0f), true},
        {2.60, "17-buy-menu", -1, 9999.0f, 9999.0f, false},
        {4.20, "18-after-buy", -1, 9999.0f, 9999.0f, false},
        // Dropped bomb: G leaves it on the floor with the pickup prompt up.
        {16.20, "23-bomb-dropped", -1, 225.0f, -26.0f, false, false, true,
         glm::vec3(17.0f, 0.0f, 5.0f) + glm::vec3(1.5f, 0.0f, 1.5f)},
        {20.30, "15-planting", -1, 225.0f, -14.0f, false, false, true,
         glm::vec3(17.0f, 0.0f, 5.0f) + glm::vec3(0.6f, 0.0f, 0.6f)},
        {22.90, "16-bomb-planted", -1, 225.0f, -22.0f, false, false, true,
         glm::vec3(17.0f, 0.0f, 5.0f) + glm::vec3(2.0f, 0.0f, 2.0f)},
        // Character line-up: both teams, one state each, then the same row from
        // the side and at arm's length, on the lowest preset too.
        {0.70, "20-lineup-near", 2, -90.0f, -4.0f, false, false, true,
         glm::vec3(0.0f, 0.0f, 24.6f), false, true},
        {2.20, "21-lineup-low", 0, -90.0f, -4.0f, false, false, true,
         glm::vec3(0.0f, 0.0f, 24.6f), false, true},
        {3.70, "22-lineup-teams", 2, -59.0f, -3.0f, false, false, true,
         glm::vec3(-6.5f, 0.0f, 20.5f), false, true},
        {5.20, "23-lineup-poses", 2, -90.0f, -5.0f, false, false, true,
         glm::vec3(-3.4f, 0.0f, 21.4f), false, true},
        {6.40, "24-lineup-front", 2, -90.0f, -2.0f, false, false, true,
         glm::vec3(-5.1f, 0.0f, 22.8f), false, true},
        {7.40, "25-lineup-back", 2, 90.0f, -2.0f, false, false, true,
         glm::vec3(-5.1f, 0.0f, 12.4f), false, true},
    };

    while (m_running && !m_window.shouldClose()) {
        m_window.pollEvents();
        // Tracers and impact marks live for exactly one frame. Without this the
        // line batch grew without bound and every tracer ever fired stayed on
        // screen.
        if (kCombatEnabled) m_lines.beginFrame();

        const double now = nowSeconds();
        double frameDelta = now - m_lastFrameSeconds;
        m_lastFrameSeconds = now;
        if (frameDelta <= 0.0) frameDelta = 1.0 / 60.0;

        if (scripted) {
            applyScriptedInput(m_captureTime);
        }
        processInput(frameDelta);

        if (menuIsOpen()) {
            // Menus freeze the world: the simulation does not advance, but the
            // scene is still drawn behind the panel.
            drawFrame();
            m_window.swapBuffers();
            ++m_framesRendered;
            continue;
        }

        updateNetworking(frameDelta);

        // A client does not advance its own simulation, so the capture clock is
        // driven by real time instead of simulated steps.
        if (m_isClient && scripted) m_captureTime += frameDelta;

        const int steps = m_fixedClock.advance(frameDelta);
        if (m_isClient) {
            // A client predicts its own body for the same span of time the server
            // would have simulated, so the two agree when the next snapshot lands.
            if (steps > 0) predictLocalFrame(static_cast<float>(steps) * m_fixedClock.step());
            if (scripted) m_captureTime += static_cast<double>(steps) * m_fixedClock.step();
        }
        for (int i = 0; i < steps && !m_isClient; ++i) {
            simulate(m_fixedClock.step());
            if (scripted) m_captureTime += m_fixedClock.step();
        }
        if (m_options.netWatch && m_isClient) watchNearestPlayer();
        applyCameraInterpolation(m_fixedClock.alpha());
        drawFrame();

        if (m_options.netWatch && m_isClient) {
            // One frame per frame, so the same body can be seen at two positions
            // a fraction of a second apart: that is what interpolation means on
            // screen, and no unit test can show it.
            if (m_netWatchFrames < 6) {
                char name[32];
                std::snprintf(name, sizeof(name), "net-watch-%d", m_netWatchFrames);
                // Where the body was drawn, against where the newest snapshot put
                // it: a drawn position between the two samples is what smooth
                // interpolation means, and a drawn position equal to the newest
                // snapshot means it is still teleporting.
                SnapshotMessage newest;
                const float renderTime =
                    static_cast<float>(nowSeconds()) - SnapshotBuffer::kInterpolationDelay;
                for (const RemotePlayer& remote : m_remotePlayers) {
                    glm::vec3 sampled(0.0f);
                    float sampledYaw = 0.0f;
                    float sampledPitch = 0.0f;
                    const bool haveSample = m_snapshots.sampleActorById(
                        static_cast<std::uint8_t>(remote.id), renderTime, &sampled, &sampledYaw,
                        &sampledPitch);
                    const glm::vec3 drawn = remote.lastDrawnFeet;
                    glm::vec3 newestFeet(0.0f);
                    bool haveNewest = false;
                    if (m_snapshots.latest(&newest)) {
                        for (int i = 0; i < newest.actorCount; ++i) {
                            if (newest.actors[i].id != static_cast<std::uint8_t>(remote.id)) continue;
                            newestFeet = glm::vec3(newest.actors[i].x, newest.actors[i].y,
                                                   newest.actors[i].z);
                            haveNewest = true;
                        }
                    }
                    const glm::vec3 torso =
                        m_scene.valid(remote.rig.torso)
                            ? m_scene.entity(remote.rig.torso).transform.position
                            : glm::vec3(-999.0f);
                    m_netWatchMinX = std::min(m_netWatchMinX, drawn.x);
                    m_netWatchMaxX = std::max(m_netWatchMaxX, drawn.x);
                    if (haveNewest) {
                        m_netWatchMaxLag =
                            std::max(m_netWatchMaxLag, glm::length(newestFeet - drawn));
                    }
                    SF_INFO("NETWATCH_FRAME %d body %u drawn=%.2f,%.2f,%.2f sampled=%d:%.2f,%.2f,%.2f "
                            "newest=%d:%.2f,%.2f,%.2f torso=%.2f,%.2f,%.2f eye=%.2f,%.2f,%.2f yaw=%.0f",
                            m_netWatchFrames, remote.id, drawn.x, drawn.y, drawn.z,
                            haveSample ? 1 : 0, sampled.x, sampled.y, sampled.z,
                            haveNewest ? 1 : 0, newestFeet.x, newestFeet.y, newestFeet.z,
                            torso.x, torso.y, torso.z, m_player.eyePosition().x,
                            m_player.eyePosition().y, m_player.eyePosition().z, m_player.yaw());
                }
                captureScreenshot(name);
                ++m_netWatchFrames;
            }
            if (m_netWatchFrames >= 6) {
                SF_INFO("NETWATCH_OK frames=%d snapshots_received=%d remote_bodies=%zu "
                        "drawn_span=%.2f lag_max=%.2f predicted_move=%.2f replay_error=%.3f "
                        "snaps=%d pending=%zu",
                        m_netWatchFrames, m_snapshotsReceived, m_remotePlayers.size(),
                        m_netWatchMaxX - m_netWatchMinX, m_netWatchMaxLag, m_predictedTravel,
                        m_maxReplayError, m_clientSnaps, m_pendingInputs.size());
                break;
            }
        }

        if (scripted) {
            for (CaptureShot& shot : shots) {
                if (shot.fired || m_captureTime < shot.time) continue;
                if (shot.onlyInLineup && !m_characterLineup) {
                    shot.fired = true;
                    continue;
                }
                if (!kCombatEnabled && shot.requiresCombat) {
                    shot.fired = true;
                    continue;
                }
                shot.fired = true;
                if (shot.hasPosition) {
                    m_player.teleport(shot.position, shot.yawDegrees, shot.pitchDegrees);
                    m_previousEyePosition = m_player.eyePosition();
                    // Settle for half a second of simulation, the way a frame of
                    // play would, so the logged pose and penetration are what a
                    // player standing there would actually get.
                    const PlayerInputState idle;
                    for (int settle = 0; settle < 60; ++settle) simulate(m_fixedClock.step());
                    m_previousEyePosition = m_player.eyePosition();
                }
                if (shot.aimAtNearestBot) {
                    float best = 1e9f;
                    glm::vec3 aim = m_player.eyePosition() + glm::vec3(0.0f, 0.0f, -1.0f);
                    for (const Bot& bot : m_bots) {
                        if (!bot.alive()) continue;
                        const float distance = glm::length(bot.feetPosition() - m_player.feetPosition());
                        if (distance < best) {
                            best = distance;
                            aim = bot.eyePosition();
                        }
                    }
                    const glm::vec3 toBot = aim - m_player.eyePosition();
                    shot.yawDegrees = std::atan2(toBot.z, toBot.x) * 180.0f / 3.14159265f;
                    shot.pitchDegrees =
                        std::asin(std::clamp(toBot.y / std::max(glm::length(toBot), 1e-3f), -1.0f, 1.0f)) *
                        180.0f / 3.14159265f;
                }
                if (shot.yawDegrees < 9000.0f) {
                    m_player.setViewAngles(shot.yawDegrees, shot.pitchDegrees);
                    m_previousYawDegrees = shot.yawDegrees;
                    m_previousPitchDegrees = shot.pitchDegrees;
                    applyCameraInterpolation(1.0);
                }
                if (shot.presetIndex >= 0) {
                    static const char* kPresetNames[] = {"LOW", "MEDIUM", "HIGH"};
                    const QualityPreset* preset =
                        qualityPresetByName(kPresetNames[shot.presetIndex]);
                    std::string presetError;
                    if (preset) adoptPreset(*preset);
                }
                drawFrame();
                char statsLine[320];
                const glm::vec3 feet = m_player.feetPosition();
                std::snprintf(statsLine, sizeof(statsLine),
                              "shot %s t=%.2fs: state %s grounded %s crouched %s feet %.2f %.2f "
                              "%.2f speed %.2f draws %d tris %d shadow draws %d preset %s "
                              "penetration %.4f ai avg %.3f ms max %.3f ms %.4f ms/bot",
                              shot.name, m_captureTime, playerStateName(m_player.state()),
                              m_player.grounded() ? "yes" : "no", m_player.crouched() ? "yes" : "no",
                              feet.x, feet.y, feet.z,
                              std::sqrt(m_player.velocity().x * m_player.velocity().x +
                                        m_player.velocity().z * m_player.velocity().z),
                              m_stats.drawCalls(), m_stats.triangles(), m_stats.shadowDrawCalls(),
                              m_renderer.preset().name.c_str(),
                              m_world.deepestPenetration(feet, m_player.capsule()),
                              m_botUpdateMs, m_botUpdateMsMax, m_botUpdateMsPerBot);
                char combatLine[256];
                std::snprintf(combatLine, sizeof(combatLine),
                              "  combat: shots %d hits %d headshots %d kills %d damage %.0f "
                              "ammo %d/%d weapon %s",
                              m_combat.shotsFired(), m_combat.hits(), m_combat.headshots(),
                              m_combat.kills(), m_combat.totalDamage(), m_arsenal.magazineAmmo(),
                              m_arsenal.reserveAmmo(), m_arsenal.current().id.c_str());
                SF_INFO("%s", combatLine);
                SF_INFO("%s", statsLine);
                captureScreenshot(shot.name);
            }
        }

        m_window.swapBuffers();
        ++m_framesRendered;

        if (scripted && (m_captureTime >= options.captureSeconds ||
                         m_framesRendered >= options.captureFrames)) {
            break;
        }
    }

    if (scripted) {
        char summary[320];
        std::snprintf(summary, sizeof(summary),
                      "RENDER_CHECK_OK frames=%d simulated=%.2fs avg_fps=%.1f draws=%d tris=%d "
                      "max_penetration=%.5fm collision_boxes=%zu final_feet=%.2f,%.2f,%.2f "
                      "cpu_ms=%.2f shadow_draws=%d net_sent=%d net_received=%d net_inputs=%d",
                      m_framesRendered, m_captureTime, m_stats.framesPerSecond(), m_stats.drawCalls(),
                      m_stats.triangles(), m_maxPenetration, m_world.boxCount(),
                      m_player.feetPosition().x, m_player.feetPosition().y,
                      m_player.feetPosition().z, m_stats.cpuMilliseconds(),
                      m_stats.shadowDrawCalls(), m_snapshotsSent, m_snapshotsReceived,
                      m_inputsReceived);
        SF_INFO("%s", summary);
        std::printf("%s\n", summary);
    }

    shutdown();
    return 0;
}

} // namespace sf
