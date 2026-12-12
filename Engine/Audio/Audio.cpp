#include "Audio/Audio.h"

#include <algorithm>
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
    "purchase"};

ma_device g_device;
bool g_deviceReady = false;
Audio* g_activeAudio = nullptr;
constexpr int kMaxVoices = 24;

struct Voice {
    const Sound* sound = nullptr;
    std::size_t cursor = 0;
    float volume = 1.0f;
    double rate = 1.0;
    bool active = false;
};

Voice g_voices[kMaxVoices];
float g_masterVolume = 0.8f;

void mixInto(float* output, ma_uint32 frames, ma_uint32 channels) {
    for (ma_uint32 frame = 0; frame < frames; ++frame) {
        float left = 0.0f;
        float right = 0.0f;
        for (Voice& voice : g_voices) {
            if (!voice.active || !voice.sound) continue;
            const Sound& sound = *voice.sound;
            const std::size_t count = sound.samples.size();
            if (voice.cursor >= count || sound.channels == 0) {
                voice.active = false;
                continue;
            }
            const float sample = sound.samples[voice.cursor] * voice.volume * g_masterVolume;
            if (sound.channels >= 2) {
                left += sample;
                right += sound.samples[voice.cursor + 1 < count ? voice.cursor + 1 : voice.cursor] *
                        voice.volume * g_masterVolume;
            } else {
                left += sample;
                right += sample;
            }
            const double advance = voice.rate * static_cast<double>(sound.sampleRate) / 48000.0;
            voice.cursor += static_cast<std::size_t>(sound.channels * std::max(1.0, advance));
            if (voice.cursor >= count) voice.active = false;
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
    mixInto(static_cast<float*>(output), frameCount, device->playback.channels);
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

    Voice* slot = nullptr;
    for (Voice& voice : g_voices) {
        if (!voice.active) {
            slot = &voice;
            break;
        }
    }
    if (!slot) return;  // every voice is busy: drop the sound rather than stutter
    slot->sound = &sound;
    slot->cursor = 0;
    slot->volume = std::clamp(volume, 0.0f, 1.0f);
    slot->rate = std::clamp(static_cast<double>(pitch), 0.25, 4.0);
    slot->active = true;
    ++m_playsStarted;
}

} // namespace sf
