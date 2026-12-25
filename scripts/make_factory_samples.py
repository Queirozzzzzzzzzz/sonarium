"""Synthesizes Sonarium's factory sounds into assets/factory (original work, no recordings).

Run from the repository root: python scripts/make_factory_samples.py
"""
import json
import math
import random
import struct
import sys
import wave
from multiprocessing import Pool
from pathlib import Path

RATE = 44100
TAU = math.tau
OUT = Path(__file__).resolve().parent.parent / "assets" / "factory"
MIDDLE_C = 261.6256


def seconds(length):
    return (i / RATE for i in range(int(length * RATE)))


def decay(t, time):
    return math.exp(-t / time)


def noise(rng):
    return rng.uniform(-1.0, 1.0)


class Filter:
    """State-variable filter: call with a sample, read low, band and high."""

    def __init__(self, hz, q=0.7):
        self.k, self.a = 0.0, 0.0
        self.s1 = self.s2 = 0.0
        self.tune(hz, q)

    def tune(self, hz, q=0.7):
        g = math.tan(math.pi * min(hz, RATE * 0.45) / RATE)
        self.g, self.k = g, 1.0 / q
        self.a = 1.0 / (1.0 + g * (g + self.k))

    def __call__(self, x):
        self.high = (x - (self.g + self.k) * self.s1 - self.s2) * self.a
        self.band = self.g * self.high + self.s1
        self.low = self.g * self.band + self.s2
        self.s1 = self.g * self.high + self.band
        self.s2 = self.g * self.band + self.low
        return self


def kick(start_hz, end_hz, sweep, length, click):
    rng, phase, out = random.Random(1), 0.0, []
    for t in seconds(length):
        phase += (end_hz + (start_hz - end_hz) * decay(t, sweep)) / RATE
        body = math.sin(TAU * phase) * decay(t, length / 4)
        out.append(math.tanh(1.8 * body) + click * noise(rng) * decay(t, 0.002))
    return out


def snare(tone_hz, body, snap, length, bright):
    rng, f, out = random.Random(2), Filter(bright, 0.8), []
    for t in seconds(length):
        tone = math.sin(TAU * tone_hz * t + 2.0 * decay(t, 0.01)) + 0.5 * math.sin(TAU * tone_hz * 1.78 * t)
        out.append(math.tanh(body * tone * decay(t, 0.045) + snap * f(noise(rng)).high * decay(t, length / 4.5)))
    return out


def clap():
    rng, f, out = random.Random(3), Filter(1500, 1.4), []
    for t in seconds(0.45):
        bursts = sum(decay(t - d, 0.006) for d in (0.0, 0.011, 0.023) if t >= d)
        tail = decay(t - 0.03, 0.075) if t >= 0.03 else 0.0
        out.append(f(noise(rng)).band * (0.7 * bursts + tail))
    return out


METAL = (2.0, 3.01, 4.16, 5.43, 6.79, 8.21)


def metal(base_hz, time, length, cut, noisy=0.4, seed=4):
    rng, f, g, out = random.Random(seed), Filter(cut, 0.8), Filter(cut, 0.8), []
    for t in seconds(length):
        squares = sum(1.0 if (base_hz * r * t) % 1.0 < 0.5 else -1.0 for r in METAL) / len(METAL)
        out.append(g(f(squares + noisy * noise(rng)).high).high * decay(t, time) * min(1.0, t * 3000))
    return out


def tom(hz):
    phase, out = 0.0, []
    for t in seconds(0.7):
        phase += hz * (1 + 0.6 * decay(t, 0.03)) / RATE
        out.append(math.tanh(1.3 * math.sin(TAU * phase) * decay(t, 0.16)))
    return out


def rim():
    return [(math.sin(TAU * 1720 * t) + 0.8 * math.sin(TAU * 820 * t)) * decay(t, 0.012) for t in seconds(0.15)]


def shaker():
    rng, f = random.Random(5), Filter(6500, 1.2)
    return [f(noise(rng)).band * min(1.0, t / 0.018) * decay(max(0.0, t - 0.018), 0.03) for t in seconds(0.2)]


def cowbell():
    f, out = Filter(1500, 1.2), []
    for t in seconds(0.5):
        x = sum(1.0 if (hz * t) % 1.0 < 0.5 else -1.0 for hz in (562.0, 845.0))
        out.append(f(x).band * (0.6 * decay(t, 0.02) + 0.4 * decay(t, 0.12)))
    return out


def water_drop(hz, rise):
    phase, out = 0.0, []
    for t in seconds(0.35):
        phase += hz * (1 + rise * min(1.0, t / 0.09)) / RATE
        out.append(math.sin(TAU * phase) * min(1.0, t / 0.002) * decay(t, 0.05))
    return out


def bubbles():
    rng = random.Random(6)
    out = [0.0] * int(1.6 * RATE)
    for _ in range(14):
        at, hz, gain = rng.uniform(0, 1.2), rng.uniform(380, 1300), rng.uniform(0.3, 1.0)
        for i, x in enumerate(water_drop(hz, rng.uniform(0.4, 1.4))):
            if int(at * RATE) + i < len(out):
                out[int(at * RATE) + i] += gain * x
    return out


def chimes():
    rng = random.Random(7)
    out = [0.0] * int(3.5 * RATE)
    for n in range(12):
        hz = MIDDLE_C * 4 * 2 ** (rng.choice((0, 2, 4, 7, 9, 12, 14)) / 12)
        at, gain = int((n * 0.09 + rng.uniform(0, 0.05)) * RATE), rng.uniform(0.3, 0.8)
        for i in range(len(out) - at):
            t = i / RATE
            out[at + i] += gain * (math.sin(TAU * hz * t) + 0.35 * math.sin(TAU * hz * 2.76 * t) * decay(t, 0.2)) * decay(t, 0.6)
    return out


def ocean():
    rng, f, out = random.Random(8), Filter(500, 0.6), []
    length = 6.0
    for i, t in enumerate(seconds(length)):
        swell = math.sin(math.pi * t / length) ** 2
        if i % 64 == 0:
            f.tune(250 + 2600 * swell, 0.6)
        out.append(f(noise(rng)).low * (0.05 + swell))
    return out


def partials(length, spec, attack=0.002):
    """spec: (ratio, level, decay seconds)."""
    return [min(1.0, t / attack) * sum(level * math.sin(TAU * MIDDLE_C * ratio * t) * decay(t, time) for ratio, level, time in spec)
            for t in seconds(length)]


def pad():
    out = []
    for t in seconds(4.0):
        x = 0.0
        for detune in (-0.0035, 0.0, 0.0035):
            for h in range(1, 9):
                x += math.sin(TAU * MIDDLE_C * h * (1 + detune) * t + h * detune * 900) / h ** 1.6
        out.append(x * min(1.0, t / 0.5) * min(1.0, (4.0 - t) / 1.2))
    return out


def pluck():
    period = RATE / MIDDLE_C
    rng, size = random.Random(9), int(period)
    line, previous, out = [noise(rng) for _ in range(size)], 0.0, []
    tuning = (1 - (period - 0.5 - size)) / (1 + (period - 0.5 - size))
    last_in = last_out = 0.0
    for i in range(int(2.0 * RATE)):
        x = line[i % size]
        averaged = 0.498 * (x + previous)
        previous = x
        last_out = tuning * averaged + last_in - tuning * last_out
        last_in = averaged
        line[i % size] = last_out
        out.append(x)
    return out


SOUNDS = {
    "Drums/Kick Deep": (kick, (150, 45, 0.045, 0.9, 0.25)),
    "Drums/Kick Punch": (kick, (260, 55, 0.022, 0.45, 0.45)),
    "Drums/Snare Crisp": (snare, (190, 0.7, 1.0, 0.32, 1400)),
    "Drums/Snare Soft": (snare, (170, 0.6, 0.55, 0.28, 900)),
    "Drums/Clap Bright": (clap, ()),
    "Drums/Rim": (rim, ()),
    "Drums/Hat Closed": (metal, (320, 0.028, 0.16, 7000)),
    "Drums/Hat Open": (metal, (320, 0.17, 0.7, 7000)),
    "Drums/Shaker": (shaker, ()),
    "Drums/Cowbell": (cowbell, ()),
    "Drums/Tom Low": (tom, (92,)),
    "Drums/Tom High": (tom, (150,)),
    "Drums/Crash": (metal, (290, 0.65, 2.6, 4200, 0.9, 11)),
    "Drums/Ride": (metal, (410, 0.5, 1.8, 5200, 0.15, 12)),
    "Nature/Water Drop": (water_drop, (620, 0.9)),
    "Nature/Bubbles": (bubbles, ()),
    "Nature/Wind Chimes": (chimes, ()),
    "Nature/Ocean Wave": (ocean, ()),
    "Melodic/Glass Bell C5": (partials, (3.0, ((1, 1, 0.9), (2.76, 0.5, 0.45), (5.4, 0.25, 0.2), (8.93, 0.12, 0.09)))),
    "Melodic/Marimba C5": (partials, (1.2, ((1, 1, 0.28), (3.93, 0.35, 0.07), (9.2, 0.15, 0.03)))),
    "Melodic/Soft Pluck C5": (pluck, ()),
    "Melodic/Warm Pad C5": (pad, ()),
}


def write(name):
    generate, arguments = SOUNDS[name]
    samples = generate(*arguments)
    fade = min(len(samples), int(0.01 * RATE))
    for i in range(fade):  # never end with a click
        samples[-1 - i] *= i / fade
    scale = 0.89 / max(abs(x) for x in samples)
    path = OUT / f"{name}.wav"
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes(b"".join(struct.pack("<h", round(x * scale * 32767)) for x in samples))
    return path.stat().st_size


if __name__ == "__main__":
    with Pool(4) as pool:
        total = sum(pool.map(write, SOUNDS))
    (OUT / "manifest.json").write_text(json.dumps([f"{name}.wav" for name in SOUNDS], indent=1) + "\n", encoding="utf-8")
    print(f"{len(SOUNDS)} sounds, {total / 1e6:.1f} MB")
    sys.exit(0)
