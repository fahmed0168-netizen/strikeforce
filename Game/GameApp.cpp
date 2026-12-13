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
#include "Game/GameConstants.h"
#include "Game/MapBuilder.h"
#include "Game/Maps.h"
#include "Game/ImportedWeapon.h"
#include "Game/BotLoadout.h"
#include "Game/BombPlan.h"
#include "Graphics/Texture.h"

namespace sf {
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
    // One label everywhere: the window, the overlay, the log and --version all
    // read the version CMakeLists.txt generates, so a build cannot name itself
    // two different things.
    config.title = SF_VERSION_DISPLAY;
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
    MapSpawns mapSpawns;
    if (!options.modeId.empty()) {
        GameMode mode = GameMode::Defusal;
        if (gameModeFromName(options.modeId, &mode)) {
            m_mode = mode;
        } else {
            SF_WARN("Unknown mode '%s', using defusal", options.modeId.c_str());
        }
    }
    // The map the last session chose, read before the level is built: the menu's
    // map row saves it here and a restart picks it up.
    std::string savedMap;
    {
        std::string text;
        if (!m_settingsPath.empty() && fsutil::readTextFile(m_settingsPath, text)) {
            const std::string key = "map ";
            std::size_t at = text.find(key);
            while (at != std::string::npos && at != 0 && text[at - 1] != '\n') {
                at = text.find(key, at + 1);
            }
            if (at != std::string::npos) {
                const std::size_t start = at + key.size();
                const std::size_t end = text.find('\n', start);
                savedMap = text.substr(start, end == std::string::npos ? std::string::npos
                                                                      : end - start);
            }
        }
    }
    const std::string wantedMap = !options.mapId.empty()
                                      ? options.mapId
                                      : (mapIndexOf(savedMap) >= 0 ? savedMap
                                                                   : std::string(defaultMapId()));
    const SpawnPoint spawn =
        kCombatEnabled ? buildMap(m_scene, m_renderer.resources(), m_world, wantedMap,
                                  m_renderer.preset().anisotropy, &m_arenaHandles, &bombSites,
                                  &mapSpawns)
                       : buildTestArena(m_scene, m_renderer.resources(), m_world,
                                        m_renderer.preset().anisotropy, &m_arenaHandles);
    m_spawnPoint = spawn;
    m_bombSites = bombSites;
    m_mapSpawns = mapSpawns;
    m_mapId = wantedMap;
    SF_INFO("Map: %s (%s)", mapAt(mapIndexOf(m_mapId)).name, m_mapId.c_str());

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
        roundConfig.mode = m_mode;
        roundConfig.matchSeconds = static_cast<float>(m_matchMinutes) * 60.0f;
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
    config.mode = m_mode;
    config.matchSeconds = static_cast<float>(m_matchMinutes) * 60.0f;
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

    // Deathmatch puts a body back in the match; defusal waits for the round.
    if (m_round.deathmatch() && m_round.phase() == RoundPhase::Live) {
        if (!m_playerAlive) {
            m_respawnTimer -= step;
            if (m_respawnTimer <= 0.0f) {
                // Come back at whichever spawn is farthest from a living body, so
                // a deathmatch does not turn into being shot on the spot.
                const SpawnPoint* best = &m_mapSpawns.attackerSlots[0];
                float bestDistance = -1.0f;
                for (int slot = 0; slot < 5; ++slot) {
                    const SpawnPoint* candidates[2] = {&m_mapSpawns.attackerSlots[slot],
                                                       &m_mapSpawns.defenderSlots[slot]};
                    for (const SpawnPoint* candidate : candidates) {
                        float nearest = 1.0e9f;
                        for (const Bot& bot : m_bots) {
                            if (!bot.alive()) continue;
                            nearest = std::min(nearest, glm::length(bot.feetPosition() -
                                                                    candidate->feetPosition));
                        }
                        if (nearest > bestDistance) {
                            bestDistance = nearest;
                            best = candidate;
                        }
                    }
                }
                const SpawnPoint& slot = *best;
                m_player.teleport(slot.feetPosition, slot.yawDegrees, 0.0f);
                m_playerHealth = 100.0f;
                m_playerArmour = 0.0f;
                m_playerAlive = true;
                SF_INFO("Deathmatch: respawned at %.1f,%.1f", static_cast<double>(slot.feetPosition.x),
                        static_cast<double>(slot.feetPosition.z));
            }
        } else {
            m_respawnTimer = m_round.config().respawnSeconds;
        }
    }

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
        const glm::vec3 highGround = mapHighGround(m_mapId);
        const glm::vec3 goals[] = {m_bombSites.siteA, m_bombSites.siteB, highGround};
        const char* names[] = {"A", "B", "high ground"};
        const int goalCount = highGround.x == 0.0f && highGround.y == 0.0f && highGround.z == 0.0f ? 2 : 3;
        for (int team = 0; team < 2; ++team) {
            for (int site = 0; site < goalCount; ++site) {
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
            // Waypoints carry the height they are walked at: the follower measures
            // arrival in three dimensions, so a waypoint left at ground level on a
            // stair sends it back down the flight it just climbed.
            {"Foundry-walkway", {{0,0,24}, {20,0,23}, {28,0,21}, {31,0,19.7f}, {31,0.24f,18.6f},
                                 {31,0.73f,16.85f}, {31,1.22f,15.05f}, {31,1.71f,13.25f},
                                 {31,2.2f,11.4f}, {31,2.2f,4}, {31,2.2f,-4}, {31,2.2f,-10}}},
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
        } else if (options.screenshotScreen == "reload") {
            // The reload animation, one frame per stage, so the pose can be
            // looked at instead of described. The frames come from the real
            // arsenal progress, the same number the game draws from.
            setScreen(Screen::Playing);
            m_cursorCaptured = true;
            m_showDebugOverlay = false;
            const double step = m_fixedClock.step();
            double elapsed = 0.0;
            while (m_running && elapsed < 20.0 && m_round.phase() != RoundPhase::Live) {
                processInput(step);
                simulate(step);
                elapsed += step;
            }
            for (int i = 0; i < 30; ++i) {
                processInput(step);
                simulate(step);
            }
            // Spend a few rounds so a reload has something to do.
            const char* wanted = std::getenv("SF_RELOAD_WEAPON");
            if (wanted != nullptr && m_arsenal.hasWeapon(wanted)) m_arsenal.equipById(wanted);
            m_arsenal.setMagazine(m_arsenal.current().id, 4);
            const float reloadSeconds = m_arsenal.current().reloadTime;
            if (!m_arsenal.startReload()) SF_WARN("RELOAD capture: the arsenal refused to reload");
            const float targets[] = {0.10f, 0.30f, 0.46f, 0.62f, 0.78f, 0.92f};
            float captured = 0.0f;
            int frameIndex = 0;
            for (float target : targets) {
                while (m_running && m_arsenal.reloading() && m_arsenal.reloadProgress() < target &&
                       captured < reloadSeconds) {
                    processInput(step);
                    simulate(step);
                    captured += static_cast<float>(step);
                }
                char name[64];
                std::snprintf(name, sizeof(name), "reload-%02d", frameIndex);
                SF_INFO("RELOAD capture %s at progress %.2f (%.2f of %.2f s)", name,
                        m_arsenal.reloadProgress(), captured, reloadSeconds);
                applyCameraInterpolation(1.0);
                drawFrame();
                captureScreenshot(name);
                ++frameIndex;
            }
            // And the frame after the reload finishes: the weapon back on the
            // sights, which is the pose it has to return to exactly.
            for (int i = 0; i < 40; ++i) {
                processInput(step);
                simulate(step);
            }
            SF_INFO("RELOAD capture reload-06 at progress %.2f (reloading %d)",
                    m_arsenal.reloadProgress(), m_arsenal.reloading() ? 1 : 0);
            applyCameraInterpolation(1.0);
            drawFrame();
            captureScreenshot("reload-06");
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

    if (options.assetCheck) {
        const int failures = runAssetCheck();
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
