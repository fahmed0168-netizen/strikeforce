#!/usr/bin/env python3
"""Generates the STRIKEFORCE sound effects.

Everything is synthesised here: noise bursts, filtered clicks and short tones.
No music and no third-party audio. Run from the repository root:

    python3 Scripts/gen_sounds.py

Writes 16-bit mono 48 kHz WAV files into Assets/Sounds/.
"""

import math
import os
import random
import struct
import wave

RATE = 48000
OUT_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "Assets", "Sounds")


def write_wav(name, samples):
    os.makedirs(OUT_DIR, exist_ok=True)
    path = os.path.join(OUT_DIR, name + ".wav")
    peak = max(1e-6, max(abs(s) for s in samples))
    scaled = [int(max(-1.0, min(1.0, s / peak * 0.92)) * 32767) for s in samples]
    with wave.open(path, "wb") as handle:
        handle.setnchannels(1)
        handle.setsampwidth(2)
        handle.setframerate(RATE)
        handle.writeframes(struct.pack("<%dh" % len(scaled), *scaled))
    return path


def envelope(index, total, attack=0.002, decay=4.0):
    t = index / RATE
    length = total / RATE
    if t < attack:
        return t / attack
    return math.exp(-decay * (t - attack) / max(length, 1e-6))


def noise_burst(seconds, decay, lowpass=0.35, crack=0.0, seed=1):
    rng = random.Random(seed)
    total = int(RATE * seconds)
    out = []
    previous = 0.0
    for i in range(total):
        white = rng.uniform(-1.0, 1.0)
        previous += lowpass * (white - previous)
        value = previous * envelope(i, total, 0.0015, decay)
        if crack > 0.0 and i < RATE * 0.01:
            value += rng.uniform(-1.0, 1.0) * crack * (1.0 - i / (RATE * 0.01))
        out.append(value)
    return out


def tone(seconds, frequency, decay=6.0, harmonics=(1.0, 0.35, 0.12)):
    total = int(RATE * seconds)
    out = []
    for i in range(total):
        t = i / RATE
        value = 0.0
        for h, gain in enumerate(harmonics, start=1):
            value += math.sin(2 * math.pi * frequency * h * t) * gain
        out.append(value * envelope(i, total, 0.004, decay))
    return out


def mix(*parts):
    length = max(len(part) for part in parts)
    out = [0.0] * length
    for part in parts:
        for i, value in enumerate(part):
            out[i] += value
    return out


def sequence(notes, note_seconds, decay=6.0):
    out = []
    for frequency in notes:
        out.extend(tone(note_seconds, frequency, decay))
    return out


def main():
    written = []

    written.append(write_wav("pistol-shot", mix(noise_burst(0.18, 9.0, 0.45, 0.5, seed=11),
                                                tone(0.10, 180, 14.0))))
    written.append(write_wav("rifle-shot", mix(noise_burst(0.22, 8.0, 0.38, 0.6, seed=12),
                                               tone(0.14, 130, 12.0))))
    written.append(write_wav("smg-shot", mix(noise_burst(0.12, 12.0, 0.55, 0.4, seed=13),
                                             tone(0.07, 240, 16.0))))
    written.append(write_wav("shotgun-shot", mix(noise_burst(0.35, 5.5, 0.25, 0.8, seed=14),
                                                 tone(0.22, 90, 9.0))))
    written.append(write_wav("sniper-shot", mix(noise_burst(0.50, 4.5, 0.22, 0.9, seed=15),
                                                tone(0.34, 70, 7.0))))
    written.append(write_wav("machinegun-shot", mix(noise_burst(0.15, 10.0, 0.40, 0.55, seed=16),
                                                    tone(0.10, 150, 13.0))))
    written.append(write_wav("knife-swing", noise_burst(0.16, 7.0, 0.75, 0.0, seed=17)))
    written.append(write_wav("dry-fire", mix(noise_burst(0.05, 26.0, 0.85, 0.3, seed=18),
                                             tone(0.03, 900, 30.0))))
    written.append(write_wav("reload", mix(noise_burst(0.06, 22.0, 0.8, 0.2, seed=19),
                                           [0.0] * int(RATE * 0.22) + noise_burst(0.09, 18.0, 0.7, 0.3, seed=20),
                                           [0.0] * int(RATE * 0.40) + noise_burst(0.07, 20.0, 0.75, 0.25, seed=21))))
    written.append(write_wav("hit-marker", tone(0.07, 1450, 18.0, (1.0, 0.2))))
    written.append(write_wav("kill-marker", sequence([1200, 1750], 0.07, 14.0)))
    written.append(write_wav("footstep", mix(noise_burst(0.09, 20.0, 0.55, 0.0, seed=22),
                                             tone(0.06, 120, 20.0, (1.0, 0.1)))))
    written.append(write_wav("jump", noise_burst(0.12, 12.0, 0.65, 0.0, seed=23)))
    written.append(write_wav("land", mix(noise_burst(0.12, 16.0, 0.45, 0.1, seed=24),
                                         tone(0.08, 90, 16.0))))
    written.append(write_wav("bomb-beep", tone(0.08, 1000, 10.0, (1.0, 0.15))))
    written.append(write_wav("bomb-planted", sequence([600, 800, 1000], 0.12, 8.0)))
    written.append(write_wav("bomb-defused", sequence([1000, 800, 600], 0.15, 7.0)))
    written.append(write_wav("round-start", sequence([440, 660, 880], 0.14, 6.0)))
    written.append(write_wav("round-win", sequence([523, 659, 784, 1046], 0.14, 5.0)))
    written.append(write_wav("round-lose", sequence([523, 440, 349, 262], 0.16, 5.0)))
    written.append(write_wav("purchase", sequence([880, 1320], 0.05, 16.0)))
    # A canister landing and venting, then a flash going off: a crack with a
    # ringing tail behind it.
    written.append(write_wav("smoke-pop", mix(noise_burst(0.55, 3.0, 0.12, 0.25, seed=31),
                                              tone(0.30, 180, 5.0, (1.0, 0.2)))))
    written.append(write_wav("flash-bang", mix(noise_burst(0.30, 9.0, 0.30, 1.0, seed=32),
                                              tone(1.10, 3100, 2.4, (1.0, 0.4, 0.2)))))

    print("wrote %d sounds to %s" % (len(written), OUT_DIR))


if __name__ == "__main__":
    main()
