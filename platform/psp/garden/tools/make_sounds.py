#!/usr/bin/env python3
"""Synthesizes the sounds and music of the garden. Needs numpy and ffmpeg."""

import subprocess
import wave
from pathlib import Path

import numpy as np

OUT = Path(__file__).resolve().parents[1] / "sounds"
RATE = 22050
rng = np.random.default_rng(3)


def t(seconds):
    return np.arange(int(seconds * RATE)) / RATE


def tone(freq, seconds, decay=6.0, harmonics=(1.0, 0.3, 0.1)):
    x = t(seconds)
    phase = 2 * np.pi * np.cumsum(np.broadcast_to(freq, x.shape)) / RATE
    y = sum(a * np.sin(phase * (i + 1)) for i, a in enumerate(harmonics))
    return y * np.exp(-x * decay) * np.minimum(x * 200, 1)


def lowpass(x, k):
    return np.convolve(x, np.ones(k) / k, "same")


def write(name, data, volume=0.8):
    data = data / np.max(np.abs(data)) * volume
    data[-64:] *= np.linspace(1, 0, 64)
    with wave.open(str(OUT / name), "wb") as f:
        f.setnchannels(1), f.setsampwidth(2), f.setframerate(RATE)
        f.writeframes((data * 32767).astype("<i2").tobytes())


def join(parts, gap):
    total = np.zeros(int((gap * len(parts) + 1.2) * RATE))
    for i, p in enumerate(parts):
        s = int(i * gap * RATE)
        total[s : s + len(p)] += p[: len(total) - s]
    end = np.nonzero(np.abs(total) > 1e-3)[0][-1]
    return total[: end + 64]


def effects():
    write("coin.wav", join([tone(988, 0.1, 20), tone(1319, 0.4, 9)], 0.07))
    write("select.wav", tone(880, 0.12, 30), 0.5)
    write("cancel.wav", tone(np.linspace(600, 380, len(t(0.14))), 0.14, 20), 0.5)
    write("buy.wav", join([tone(f, 0.35, 9) for f in (784, 988, 1175, 1568)], 0.07))
    chirp = lambda a, b, s: tone(a + (b - a) * np.sin(np.linspace(0, np.pi / 1.4, len(t(s)))), s, 7, (1, 0.5, 0.25, 0.1))
    write("chirp.wav", join([chirp(700, 1100, 0.13), chirp(850, 1350, 0.2)], 0.12))
    write("sad.wav", chirp(800, 460, 0.45))
    write("munch.wav", join([lowpass(rng.normal(size=1400), 5) * np.exp(-t(1400 / RATE + 1e-6)[:1400] * 45) for _ in range(3)], 0.11))
    x = t(0.6)
    write("splash.wav", lowpass(rng.normal(size=len(x)), 4) * np.exp(-x * 7) * np.minimum(x * 90, 1) + 0.3 * tone(np.linspace(500, 160, len(x)), 0.6, 9))
    write("levelup.wav", join([tone(f, 0.5, 6) for f in (523, 659, 784, 1047, 1319)], 0.08))
    x = t(1.2)
    hum = np.sin(2 * np.pi * np.cumsum(150 + 6 * np.sin(2 * np.pi * x * 10)) / RATE) + 0.5 * np.sin(2 * np.pi * 300 * x) + 0.3 * np.sin(2 * np.pi * 450 * x)
    write("teleport.wav", hum * (0.7 + 0.3 * np.sin(2 * np.pi * x * 10)), 0.55)
    write("arrive.wav", tone(np.linspace(300, 1500, len(t(0.7))), 0.7, 3) + 0.5 * tone(np.linspace(450, 2200, len(t(0.7))), 0.7, 4))


def music(name, tempo, chords, scale, seed, wet, wave_harmonics):
    """Eight bars of bells over soft chords, that loop."""
    r = np.random.default_rng(seed)
    beat = 60 / tempo
    length = int(len(chords) * 4 * beat * RATE)
    out = np.zeros(length)

    def add(data, start, gain):
        i = (int(start * RATE) + np.arange(len(data))) % length  # Tails wrap around.
        np.add.at(out, i, data * gain)

    freq = lambda n: 440 * 2 ** ((n - 69) / 12)
    for bar, chord in enumerate(chords):
        start = bar * 4 * beat
        x = t(4 * beat + 0.8)
        envelope = np.minimum(x / 0.5, 1) * np.minimum((x[-1] - x) / 0.8, 1)
        for n in chord:
            for detune in (0.997, 1.003):
                add(np.sin(2 * np.pi * freq(n) * detune * x) * envelope, start, 0.07)
        add(tone(freq(chord[0] - 12), 1.2, 2.5, (1, 0.4)), start, 0.3)
        add(tone(freq(chord[0] - 12), 0.8, 3.5, (1, 0.4)), start + 2.5 * beat, 0.2)
        for step in range(8):
            if r.random() < 0.62:
                n = scale[r.integers(len(scale))] if step % 4 else chord[r.integers(1, len(chord))] + 12
                note = tone(freq(n), 1.4, 3.2, wave_harmonics)
                add(note, start + step * beat / 2, 0.16)
                add(note, start + step * beat / 2 + beat * 0.75, 0.16 * wet)
    out = out / np.max(np.abs(out)) * 0.6
    raw = (out * 32767).astype("<i2").tobytes()
    subprocess.run(
        ["ffmpeg", "-y", "-v", "error", "-f", "s16le", "-ar", str(RATE), "-ac", "1", "-i", "-", "-c:a", "libvorbis", "-q:a", "1", str(OUT / name)],
        input=raw, check=True,
    )  # fmt: skip


if __name__ == "__main__":
    OUT.mkdir(exist_ok=True)
    effects()
    major = [72, 74, 76, 79, 81, 84]
    music("meadow.ogg", 96, [(60, 64, 67, 71), (57, 60, 64, 67), (53, 57, 60, 64), (55, 59, 62, 67)] * 2, major, 1, 0.5, (1, 0.2, 0.05))
    music("park.ogg", 126, [(62, 66, 69, 73), (55, 59, 62, 66), (57, 61, 64, 69), (62, 66, 69, 74)] * 2, [74, 76, 78, 81, 83, 86], 8, 0.25, (1, 0.5, 0.3, 0.15))
    music("night.ogg", 72, [(57, 60, 64, 71), (53, 57, 60, 67), (50, 53, 57, 64), (52, 55, 59, 62)], [69, 72, 74, 76, 79, 83], 5, 0.7, (1, 0.1))
    print(f"Wrote {len(list(OUT.iterdir()))} sounds")
