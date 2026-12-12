#include "Audio/Audio.h"

#include <algorithm>
#include <chrono>

#include <glm/glm.hpp>
#include <mutex>
#include <cmath>
#include <cstring>

#include "Core/FileSystem.h"
#include "Core/Log.h"
#include "Resources/BuiltinAssets.h"

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

namespace sf {
namespace {

const char* const kSoundNames[] = {
    "pistol-shot", "rifle-shot",   "smg-shot",    "shotgun-shot", "sniper-shot",
    "machinegun-shot", "knife-swing", "dry-fire",  "reload",       "hit-marker",
    "kill-marker", "footstep",     "jump",        "land",         "bomb-beep",
    "bomb-planted", "bomb-defused", "round-start", "round-win",   "round-lose",
    "purchase",     "smoke-pop",   "flash-bang"};

ma_device g_device;
bool g_deviceReady = false;
std::mutex g_voiceMutex;
constexpr int kMaxVoices = Audio::kMaxVoices;

struct Voice {
    const Sound* sound = nullptr;
    double cursor = 0.0;
    float volume = 1.0f;
    double rate = 1.0;
    bool active = false;
    /// Per-ear gains from the source's place in the world. Both are 1 for a
    /// sound that has no position, like your own weapon.
    float gainLeft = 1.0f;
    float gainRight = 1.0f;
};

glm::vec3 g_listenerPosition(0.0f);
glm::vec3 g_listenerRight(1.0f, 0.0f, 0.0f);
glm::vec3 g_listenerForward(0.0f, 0.0f, 1.0f);

Voice g_voices[kMaxVoices];
float g_masterVolume = 0.8f;

void mixInto(float* output, ma_uint32 frames, ma_uint32 channels) {
    for (ma_uint32 frame = 0; frame < frames; ++frame) {
        float left = 0.0f;
        float right = 0.0f;
        for (Voice& voice : g_voices) {
            if (!voice.active || !voice.sound) continue;
            const Sound& sound = *voice.sound;
            if (sound.channels == 0) { voice.active = false; continue; }
            const std::size_t count = sound.samples.size() / sound.channels;
            const std::size_t frameIndex = static_cast<std::size_t>(voice.cursor);
            if (frameIndex >= count) { voice.active = false; continue; }
            const std::size_t nextFrame = std::min(frameIndex + 1, count - 1);
            const float t = static_cast<float>(voice.cursor - static_cast<double>(frameIndex));
            const float gain = voice.volume * g_masterVolume;
            const auto sample = [&](std::size_t channel) {
                const float a = sound.samples[frameIndex * sound.channels + channel];
                const float b = sound.samples[nextFrame * sound.channels + channel];
                return (a + (b - a) * t) * gain;
            };
            left += sample(0) * voice.gainLeft;
            right += sample(sound.channels >= 2 ? 1u : 0u) * voice.gainRight;
            voice.cursor += voice.rate * static_cast<double>(sound.sampleRate) / 48000.0;
            if (voice.cursor >= static_cast<double>(count)) voice.active = false;
        }
        output[frame * channels + 0] = std::clamp(left, -1.0f, 1.0f);
        if (channels > 1) output[frame * channels + 1] = std::clamp(right, -1.0f, 1.0f);
        for (ma_uint32 extra = 2; extra < channels; ++extra) {
            output[frame * channels + extra] = output[frame * channels + 0];
        }
    }
}

void dataCallback(ma_device* device, void* output, const void* input, ma_uint32 frameCount) {
    (void)input;
    if (!output) return;
    std::memset(output, 0, static_cast<std::size_t>(frameCount) * device->playback.channels *
                              sizeof(float));
    const std::unique_lock<std::mutex> lock(g_voiceMutex, std::try_to_lock);
    if (lock.owns_lock()) mixInto(static_cast<float*>(output), frameCount, device->playback.channels);
}

} // namespace

bool Audio::init(std::string* error) {
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = 48000;
    config.dataCallback = dataCallback;
    config.periodSizeInFrames = 512;

    if (ma_device_init(nullptr, &config, &g_device) != MA_SUCCESS) {
        if (error) *error = "audio device could not be opened";
        return false;
    }
    if (ma_device_start(&g_device) != MA_SUCCESS) {
        ma_device_uninit(&g_device);
        if (error) *error = "audio device could not be started";
        return false;
    }
    g_deviceReady = true;
    m_initialised = true;
    m_sounds.assign(static_cast<std::size_t>(SoundId::Count), Sound{});
    SF_INFO("Audio: %u Hz, %u channels", g_device.sampleRate, g_device.playback.channels);
    return true;
}

void Audio::shutdown() {
    if (g_deviceReady) {
        ma_device_uninit(&g_device);
        g_deviceReady = false;
    }
    m_initialised = false;
    for (Voice& voice : g_voices) voice = {};
    m_sounds.clear();
}

void Audio::loadFromDirectory(const std::string& directory) {
    if (m_sounds.empty()) m_sounds.assign(static_cast<std::size_t>(SoundId::Count), Sound{});
    for (int i = 0; i < static_cast<int>(SoundId::Count); ++i) {
        const std::string path =
            fsutil::joinPath(directory, std::string(kSoundNames[i]) + ".wav");
        std::vector<unsigned char> bytes;
        if (!fsutil::readBinaryFile(path, bytes)) {
            // No file: use the copy baked into the executable.
            const void* baked = builtin::soundData(i);
            const int bakedSize = builtin::soundSize(i);
            if (!baked || bakedSize <= 0) {
                SF_WARN("Audio: %s is missing and there is no baked copy", path.c_str());
                continue;
            }
            const auto* start = static_cast<const unsigned char*>(baked);
            bytes.assign(start, start + bakedSize);
        }
        ma_decoder decoder;
        // Decode straight to 32 bit float at the device rate. Without this the
        // decoder hands back 16 bit integer samples and they get read into a
        // float buffer, which loads "successfully" and plays as silence.
        ma_decoder_config decoderConfig =
            ma_decoder_config_init(ma_format_f32, 2, 48000);
        if (ma_decoder_init_memory(bytes.data(), bytes.size(), &decoderConfig, &decoder) !=
            MA_SUCCESS) {
            SF_WARN("Audio: %s could not be decoded", path.c_str());
            continue;
        }
        ma_uint64 frames = 0;
        if (ma_decoder_get_length_in_pcm_frames(&decoder, &frames) != MA_SUCCESS || frames == 0) {
            ma_decoder_uninit(&decoder);
            continue;
        }
        Sound& sound = m_sounds[static_cast<std::size_t>(i)];
        sound.channels = decoder.outputChannels;
        sound.sampleRate = decoder.outputSampleRate;
        sound.samples.resize(static_cast<std::size_t>(frames) * sound.channels);
        ma_uint64 read = 0;
        ma_decoder_read_pcm_frames(&decoder, sound.samples.data(), frames, &read);
        ma_decoder_uninit(&decoder);
        sound.samples.resize(static_cast<std::size_t>(read) * sound.channels);
        if (sound.samples.empty()) continue;
        ++m_loadedCount;
    }
    SF_INFO("Audio: %d of %d sounds loaded (files from %s, baked copies otherwise)",
            m_loadedCount, static_cast<int>(SoundId::Count), directory.c_str());
}

void Audio::setMasterVolume(float volume) {
    m_masterVolume = std::clamp(volume, 0.0f, 1.0f);
    const std::lock_guard<std::mutex> lock(g_voiceMutex);
    g_masterVolume = m_masterVolume;
}

float Audio::peakLevel(SoundId id) const {
    const std::size_t index = static_cast<std::size_t>(id);
    if (index >= m_sounds.size()) return 0.0f;
    float peak = 0.0f;
    for (float sample : m_sounds[index].samples) peak = std::max(peak, std::fabs(sample));
    return peak;
}

void Audio::play(SoundId id, float volume, float pitch) {
    if (!m_initialised) return;
    const std::size_t index = static_cast<std::size_t>(id);
    if (index >= m_sounds.size()) return;
    const Sound& sound = m_sounds[index];
    if (sound.samples.empty()) return;

    const std::lock_guard<std::mutex> lock(g_voiceMutex);
    Voice* slot = nullptr;
    for (Voice& voice : g_voices) {
        if (!voice.active) {
            slot = &voice;
            break;
        }
    }
    if (!slot) {
        // Every voice is busy. Take the quietest one instead of throwing the new
        // sound away: the quietest voice is the one he is least likely to miss,
        // and a firefight then keeps the sounds near him instead of the ones
        // that happened to start first.
        float quietest = -1.0f;
        for (Voice& voice : g_voices) {
            const float loudness = voice.volume * std::max(voice.gainLeft, voice.gainRight);
            if (quietest < 0.0f || loudness < quietest) {
                quietest = loudness;
                slot = &voice;
            }
        }
        const float incoming = std::clamp(volume, 0.0f, 1.0f);
        if (!slot || quietest > incoming) return;
    }
    slot->sound = &sound;
    slot->cursor = 0;
    slot->volume = std::clamp(volume, 0.0f, 1.0f);
    slot->rate = std::clamp(static_cast<double>(pitch), 0.25, 4.0);
    slot->gainLeft = 1.0f;
    slot->gainRight = 1.0f;
    slot->active = true;
    ++m_playsStarted;
}

void Audio::setListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up) {
    const std::lock_guard<std::mutex> lock(g_voiceMutex);
    g_listenerPosition = position;
    glm::vec3 right = glm::cross(forward, up);
    if (glm::length(right) < 1e-4f) right = glm::vec3(1.0f, 0.0f, 0.0f);
    g_listenerRight = glm::normalize(right);
    g_listenerForward = glm::length(forward) > 1e-4f ? glm::normalize(forward)
                                                     : glm::vec3(0.0f, 0.0f, 1.0f);
}

Audio::SpatialGains Audio::spatialGains(const glm::vec3& source, const glm::vec3& listener,
                                        const glm::vec3& listenerRight,
                                        const glm::vec3& listenerForward, float maxDistance,
                                        float referenceDistance) {
    SpatialGains gains;
    const glm::vec3 toSource = source - listener;
    gains.distance = glm::length(toSource);
    if (gains.distance >= maxDistance) {
        gains.attenuation = 0.0f;
        gains.left = 0.0f;
        gains.right = 0.0f;
        return gains;
    }
    // Inverse-distance falloff, and a straight fade to nothing at the limit so a
    // sound never cuts out in one step.
    const float falloff = referenceDistance / (referenceDistance + gains.distance);
    const float fade = 1.0f - gains.distance / maxDistance;
    // His ears are on the front of his head: a bot walking behind him at the
    // same distance is quieter than the same bot in front of him.
    float behind = 0.0f;
    if (gains.distance > 1e-4f && glm::length(listenerForward) > 1e-4f) {
        const glm::vec3 direction = toSource / gains.distance;
        behind = 0.5f * (1.0f - glm::dot(direction, glm::normalize(listenerForward)));
    }
    const float rear = 1.0f - 0.30f * behind;
    gains.attenuation = falloff * fade * rear;

    // Constant-power pan: straight ahead is equal in both ears, hard left is all
    // left, and the total loudness stays the same as it swings across.
    float pan = 0.0f;
    if (gains.distance > 1e-4f) {
        const glm::vec3 direction = toSource / gains.distance;
        pan = std::clamp(glm::dot(direction, listenerRight), -1.0f, 1.0f);
        // Shaped, not linear: a bot firing almost at your face must sound almost
        // in front. Linear panning puts a 10 degree sound a third of the way to
        // one ear, which reads as "beside me" when it is not.
        pan = (pan < 0.0f ? -1.0f : 1.0f) * std::pow(std::fabs(pan), 1.6f);
    }
    const float angle = (pan * 0.5f + 0.5f) * 1.5707963f;
    gains.left = std::cos(angle) * gains.attenuation;
    gains.right = std::sin(angle) * gains.attenuation;
    return gains;
}

void Audio::playAt(SoundId id, const glm::vec3& position, float volume, float pitch) {
    if (!m_initialised) return;
    const std::size_t index = static_cast<std::size_t>(id);
    if (index >= m_sounds.size()) return;
    const Sound& clip = m_sounds[index];
    if (clip.samples.empty()) return;

    SpatialGains gains;
    {
        const std::lock_guard<std::mutex> lock(g_voiceMutex);
        gains = spatialGains(position, g_listenerPosition, g_listenerRight, g_listenerForward);
    }
    if (gains.left <= 0.0f && gains.right <= 0.0f) return;

    const std::lock_guard<std::mutex> lock(g_voiceMutex);
    Voice* slot = nullptr;
    for (Voice& voice : g_voices) {
        if (!voice.active) {
            slot = &voice;
            break;
        }
    }
    if (!slot) {
        // Same policy as play: steal the quietest voice rather than drop a sound
        // that is closer and louder than what is already playing.
        float quietest = -1.0f;
        for (Voice& voice : g_voices) {
            const float loudness = voice.volume * std::max(voice.gainLeft, voice.gainRight);
            if (quietest < 0.0f || loudness < quietest) {
                quietest = loudness;
                slot = &voice;
            }
        }
        const float incoming = std::clamp(volume, 0.0f, 1.0f) * std::max(gains.left, gains.right);
        if (!slot || quietest > incoming) return;
    }
    slot->sound = &clip;
    slot->cursor = 0;
    slot->volume = std::clamp(volume, 0.0f, 1.0f);
    slot->rate = std::clamp(static_cast<double>(pitch), 0.25, 4.0);
    slot->gainLeft = gains.left;
    slot->gainRight = gains.right;
    slot->active = true;
    ++m_playsStarted;
}

int Audio::activeVoices() const {
    int count = 0;
    for (const Voice& voice : g_voices) {
        if (voice.active) ++count;
    }
    return count;
}

double Audio::benchmarkMix(int voices, int frames, float* outMilliseconds, float* outPeak) {
    if (!m_initialised || m_sounds.empty() || frames <= 0) return 0.0;
    // Point every voice at the rifle shot and run the real mixer over a scratch
    // buffer, so the number is the mixer's own cost and not an estimate.
    const Sound& shot = m_sounds[static_cast<std::size_t>(SoundId::RifleShot)];
    if (shot.samples.empty()) return 0.0;
    const int count = std::clamp(voices, 1, kMaxVoices);
    {
        const std::lock_guard<std::mutex> lock(g_voiceMutex);
        for (int i = 0; i < kMaxVoices; ++i) {
            Voice& voice = g_voices[i];
            voice.sound = i < count ? &shot : nullptr;
            voice.cursor = 0.0;
            voice.volume = 0.5f;
            voice.rate = 1.0;
            voice.gainLeft = 0.6f;
            voice.gainRight = 0.6f;
            voice.active = i < count;
        }
    }
    std::vector<float> buffer(static_cast<std::size_t>(frames) * 2, 0.0f);
    const auto started = std::chrono::steady_clock::now();
    const int passes = 20;
    for (int pass = 0; pass < passes; ++pass) {
        const std::lock_guard<std::mutex> lock(g_voiceMutex);
        for (Voice& voice : g_voices) {
            if (voice.active) voice.cursor = 0.0;
        }
        mixInto(buffer.data(), static_cast<ma_uint32>(frames), 2);
    }
    const auto finished = std::chrono::steady_clock::now();
    const double totalMs =
        std::chrono::duration<double, std::milli>(finished - started).count() / passes;
    if (outMilliseconds) *outMilliseconds = static_cast<float>(totalMs);
    if (outPeak) {
        float peak = 0.0f;
        for (float sample : buffer) peak = std::max(peak, std::fabs(sample));
        *outPeak = peak;
    }
    const double bufferMs = static_cast<double>(frames) / 48.0;   // 48 kHz
    return totalMs / bufferMs * 100.0;
}

const Sound& Audio::sound(SoundId id) const {
    static const Sound empty;
    const std::size_t index = static_cast<std::size_t>(id);
    if (index >= m_sounds.size()) return empty;
    return m_sounds[index];
}

} // namespace sf
