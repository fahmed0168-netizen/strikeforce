#pragma once

#include <string>
#include <vector>

#include <glm/glm.hpp>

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

    /// Where the ears are and which way they face. Everything played with playAt
    /// is placed against this, so a shot on your left arrives in the left ear.
    void setListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up);

    /// Plays a sound at a point in the world: quieter with distance and panned to
    /// the side it comes from. The gain maths lives in spatialGains so the probe
    /// and the mixer cannot drift apart.
    void playAt(SoundId id, const glm::vec3& position, float volume = 1.0f, float pitch = 1.0f);

    struct SpatialGains {
        float left = 1.0f;
        float right = 1.0f;
        float distance = 0.0f;
        float attenuation = 1.0f;
    };
    static SpatialGains spatialGains(const glm::vec3& source, const glm::vec3& listener,
                                     const glm::vec3& listenerRight,
                                     const glm::vec3& listenerForward = glm::vec3(0.0f, 0.0f, 1.0f),
                                     float maxDistance = 45.0f,
                                     float referenceDistance = 4.0f);

    /// Read-only access for the audio probe, which mixes a sound offline to prove
    /// the panning and the distance falloff.
    const Sound& sound(SoundId id) const;

    int activeVoices() const;
    static constexpr int kMaxVoices = 24;

    /// Fills every voice with a sound and times mixing `frames` of audio through
    /// the real mixer. Used to report what the audio costs on the target machine
    /// instead of guessing.
    double benchmarkMix(int voices, int frames, float* outMilliseconds,
                        float* outPeak = nullptr);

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
