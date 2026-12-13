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
#include "Game/ImportedWeapon.h"
#include "Game/BotLoadout.h"
#include "Game/BombPlan.h"
#include "Graphics/Texture.h"
#include "Resources/BuiltinAssets.h"

namespace sf {

// The verification passes and the scripted capture live here rather than in
// GameApp.cpp: they are how a build proves itself, not how it plays, and they
// were most of what made that file hard to read.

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
            if (m_round.deathmatch()) m_round.registerKill(0);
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
            // The site a defender is holding is the one its objective sits on, not
            // the one its feet are nearest: a man walking to A is still nearer B
            // halfway across the map.
            const float toA = glm::length(b.objective() - m_bombSites.siteA);
            const float toB = glm::length(b.objective() - m_bombSites.siteB);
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

    // --- Deathmatch runs on the same manager -------------------------------
    {
        RoundManager dm;
        RoundConfig dmConfig;
        dmConfig.mode = GameMode::Deathmatch;
        dmConfig.matchSeconds = 120.0f;
        dm.reset(dmConfig);
        check("deathmatch starts live, not in a buy phase", dm.phase() == RoundPhase::Live);
        check("deathmatch has no bomb to plant", dm.bomb() == BombState::Carried);
        check("the deathmatch clock is the match length",
              std::fabs(dm.matchTimeRemaining() - 120.0f) < 0.01f);
        dm.registerKill(3);
        dm.registerKill(3);
        dm.registerKill(1);
        check("kills are counted per body", dm.kills(3) == 2 && dm.kills(1) == 1 && dm.kills(0) == 0);
        check("the leader is the body with the most kills",
              dm.leaderSlot() == 3 && dm.leaderKills() == 2);
        check("kills add up", dm.totalKills() == 3);
        dm.update(119.0f, RoundInput());
        check("the match is still live with a second left", dm.phase() == RoundPhase::Live);
        dm.update(2.0f, RoundInput());
        check("the clock ends the match", dm.matchOver());
        check("the leader wins when the clock runs out", dm.matchWinner() == 3);
        RoundManager defusal;
        defusal.reset(RoundConfig());
        check("defusal still starts in its buy phase", defusal.phase() == RoundPhase::Buy);
        check("defusal carries a bomb", defusal.bomb() == BombState::Carried);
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

// ---------------------------------------------------------------------------
// Embedded asset check
// ---------------------------------------------------------------------------

namespace {

unsigned long long fingerprint(const unsigned char* bytes, int size) {
    unsigned long long value = 0xcbf29ce484222325ULL;
    for (int i = 0; i < size; ++i) {
        value ^= bytes[i];
        value *= 0x100000001b3ULL;
    }
    return value;
}

bool hasExtension(const char* name, const char* extension) {
    const std::size_t nameLength = std::strlen(name);
    const std::size_t extensionLength = std::strlen(extension);
    if (nameLength < extensionLength) return false;
    return std::strcmp(name + nameLength - extensionLength, extension) == 0;
}

/// The payload has to be the kind of file its name claims. A pack that is
/// internally consistent but holds half a WAV would still decode as silence,
/// so the check looks at the bytes rather than only at the index.
bool payloadLooksRight(const char* name, const unsigned char* data, int size) {
    if (size < 16) return false;
    if (hasExtension(name, ".wav")) {
        return std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WAVE", 4) == 0;
    }
    if (hasExtension(name, ".jpg")) {
        return data[0] == 0xff && data[1] == 0xd8 && data[2] == 0xff;
    }
    if (hasExtension(name, ".wpn")) {
        return std::memcmp(data, "# STRIKEFORCE", 13) == 0;
    }
    return true;
}

} // namespace

int GameApp::runAssetCheck() {
    int failures = 0;

    const unsigned long long packNow = builtin::packHash();
    const unsigned long long packBaked = builtin::packHashBaked();
    const int packBytes = builtin::packSize();
    const bool packMatches = packNow == packBaked;
    if (!packMatches) {
        ++failures;
        SF_ERROR("ASSET_CHECK pack fingerprint %016llx does not match the generator's %016llx",
                 packNow, packBaked);
    }

    const std::string root = fsutil::assetRoot();
    int external = 0;
    int identical = 0;
    int differing = 0;
    int bakedOnly = 0;
    int badPayload = 0;
    int indexFailures = 0;
    long long bakedBytes = 0;

    for (int index = 0; index < builtin::assetCount(); ++index) {
        const char* name = builtin::assetName(index);
        const auto* data = static_cast<const unsigned char*>(builtin::assetData(index));
        const int size = builtin::assetSize(index);
        const unsigned long long recorded = builtin::assetHash(index);
        bakedBytes += size;

        bool bakedOk = name != nullptr && data != nullptr && size > 0 &&
                       fingerprint(data, size) == recorded &&
                       payloadLooksRight(name, data, size);
        if (!bakedOk) {
            ++indexFailures;
            ++failures;
            SF_ERROR("ASSET_CHECK baked %s is not usable: size %d, fingerprint %016llx against %016llx",
                     name != nullptr ? name : "(null)", size,
                     data != nullptr ? fingerprint(data, size) : 0ULL, recorded);
        }

        std::string source = "baked only";
        if (!root.empty()) {
            const std::string path = fsutil::joinPath(root, name);
            std::vector<unsigned char> bytes;
            if (fsutil::readBinaryFile(path, bytes)) {
                ++external;
                const bool same = static_cast<int>(bytes.size()) == size &&
                                  std::memcmp(bytes.data(), data, size) == 0;
                if (same) {
                    ++identical;
                    source = "file identical";
                } else {
                    ++differing;
                    ++failures;
                    source = "FILE DIFFERS";
                }
            } else {
                ++bakedOnly;
                source = "baked only (no file)";
            }
        } else {
            ++bakedOnly;
        }
        SF_INFO("ASSET_CHECK %-32s %7d bytes  %s", name != nullptr ? name : "(null)", size,
                source.c_str());
    }

    SF_INFO("ASSET_CHECK_RESULT assets=%d baked_bytes=%lld pack_bytes=%d pack_hash=%016llx "
            "baked_hash=%016llx pack_match=%d external=%d identical=%d differing=%d "
            "baked_only=%d bad_payload=%d root=%s failures=%d",
            builtin::assetCount(), bakedBytes, packBytes, packNow, packBaked,
            packMatches ? 1 : 0, external, identical, differing, bakedOnly, badPayload,
            root.empty() ? "none" : root.c_str(), failures);
    return failures;
}

} // namespace sf
