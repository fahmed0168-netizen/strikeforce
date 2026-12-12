#pragma once

#include <string>
#include <vector>

namespace sf {

/// One decoded sound, kept in memory for the life of the game.
struct Sound {
    std::vector<float> samples;
    unsigned int channels = 1;
    unsigned int sampleRate = 48000;
};

/// Names of the sounds the game uses. A missing file is not fatal: the sound
/// simply does not play, and the log says which one.
enum class SoundId {
    PistolShot,
    RifleShot,
    SmgShot,
    ShotgunShot,
    SniperShot,
    MachineGunShot,
    KnifeSwing,
    DryFire,
    Reload,
    HitMarker,
    KillMarker,
    Footstep,
    Jump,
    Land,
    BombBeep,
    BombPlanted,
    BombDefused,
    RoundStart,
    RoundWin,
    RoundLose,
    Purchase,
    SmokePop,
    FlashBang,
    Count
};

/// Sound effects. No music: this build ships effects only.
class Audio {
public:
    bool init(std::string* error);
    void shutdown();

    /// Loads Assets/Sounds/<name>.wav for every sound. Missing files are logged
    /// and skipped.
    void loadFromDirectory(const std::string& directory);

    /// Plays a one shot. Volume is 0..1, pitch shifts playback rate.
    void play(SoundId id, float volume = 1.0f, float pitch = 1.0f);

    void setMasterVolume(float volume);
    float masterVolume() const { return m_masterVolume; }
    bool enabled() const { return m_initialised; }
    int loadedCount() const { return m_loadedCount; }
    int playsStarted() const { return m_playsStarted; }

    /// Loudest sample in a loaded sound, 0..1. Used to prove the decoded data is
    /// real audio and not silence.
    float peakLevel(SoundId id) const;

private:
    bool m_initialised = false;
    float m_masterVolume = 0.8f;
    int m_loadedCount = 0;
    int m_playsStarted = 0;
    std::vector<Sound> m_sounds;
};

} // namespace sf
