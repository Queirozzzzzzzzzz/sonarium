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


def conga(hz):
    phase, rng, f, out = 0.0, random.Random(13), Filter(1800, 1.0), []
    for t in seconds(0.5):
        phase += hz * (1 + 0.12 * decay(t, 0.012)) / RATE
        out.append(math.sin(TAU * phase) * decay(t, 0.1) + 0.4 * math.sin(TAU * phase * 1.59) * decay(t, 0.035) + 0.5 * f(noise(rng)).band * decay(t, 0.006))
    return out


def clave():
    return [(math.sin(TAU * 2480 * t) + 0.25 * math.sin(TAU * 4960 * t)) * decay(t, 0.022) for t in seconds(0.18)]


def snap():
    rng, f, out = random.Random(14), Filter(2300, 3.0), []
    for t in seconds(0.25):
        burst = decay(t, 0.003) + (1.2 * decay(t - 0.012, 0.02) if t >= 0.012 else 0.0)
        out.append(f(noise(rng)).band * burst)
    return out


def tambourine():
    rng, f, out = random.Random(15), Filter(8200, 2.0), []
    jingles = [rng.uniform(5200, 11000) for _ in range(9)]
    for t in seconds(0.45):
        ring = sum(math.sin(TAU * hz * t + n) for n, hz in enumerate(jingles)) / 9
        shake = min(1.0, t / 0.004) * (decay(t, 0.03) + 0.35 * decay(t, 0.11))
        out.append((ring + 0.9 * f(noise(rng)).band) * shake)
    return out


def zap():
    phase, out = 0.0, []
    for t in seconds(0.35):
        phase += (90 + 3400 * decay(t, 0.028)) / RATE
        out.append(math.sin(TAU * phase) * decay(t, 0.07))
    return out


def rain():
    rng, body, hiss, out = random.Random(16), Filter(900, 0.6), Filter(5200, 0.7), []
    length, drops = 6.0, [0.0] * int(6.0 * RATE)
    for _ in range(520):
        at, hz, gain = rng.randrange(len(drops) - 900), rng.uniform(1800, 6500), rng.uniform(0.05, 0.5) ** 2
        for i in range(900):
            drops[at + i] += gain * math.sin(TAU * hz * i / RATE) * decay(i / RATE, 0.0035)
    for i, t in enumerate(seconds(length)):
        edge = min(1.0, t / 0.8, (length - t) / 0.8)
        x = noise(rng)
        out.append(edge * (0.10 * body(x).low + 0.05 * hiss(x).band + drops[i]))
    return out


def birds():
    rng = random.Random(17)
    out = [0.0] * int(4.0 * RATE)
    at = 0.1
    while at < 3.4:
        base, up, notes = rng.uniform(2600, 4600), rng.uniform(-0.25, 0.45), rng.randint(2, 6)
        gain = rng.uniform(0.3, 1.0)
        for _ in range(notes):
            length, phase = rng.uniform(0.04, 0.09), 0.0
            for i in range(int(length * RATE)):
                part = i / (length * RATE)
                phase += base * (1 + up * part + 0.04 * math.sin(TAU * 38 * i / RATE)) / RATE
                n = int(at * RATE) + i
                if n < len(out):
                    out[n] += gain * math.sin(TAU * phase) * math.sin(math.pi * part) ** 2
            at += length + rng.uniform(0.02, 0.06)
        at += rng.uniform(0.15, 0.5)
    return out


def sweep(length, start_hz, end_hz, rising, tone):
    """Filtered noise that rises towards its end, or falls away from its start."""
    rng, f, phase, out = random.Random(18), Filter(start_hz, 2.2), 0.0, []
    for i, t in enumerate(seconds(length)):
        part = t / length
        hz = start_hz * (end_hz / start_hz) ** part
        if i % 32 == 0:
            f.tune(hz, 2.2)
        phase += hz * 0.25 / RATE
        level = part ** 2 if rising else (1 - part) ** 2
        out.append(level * (f(noise(rng)).band + tone * math.sin(TAU * phase)))
    return out


def whoosh():
    rng, f, out = random.Random(19), Filter(400, 1.6), []
    for i, t in enumerate(seconds(1.1)):
        swell = math.sin(math.pi * min(1.0, t / 1.1)) ** 3
        if i % 32 == 0:
            f.tune(300 + 4200 * swell, 1.6)
        out.append(f(noise(rng)).band * swell)
    return out


def impact():
    rng, f, phase, out = random.Random(20), Filter(2600, 0.7), 0.0, []
    for i, t in enumerate(seconds(3.0)):
        phase += (34 + 90 * decay(t, 0.05)) / RATE
        if i % 32 == 0:
            f.tune(120 + 5000 * decay(t, 0.25), 0.7)
        out.append(math.tanh(2.0 * math.sin(TAU * phase) * decay(t, 0.55) + 1.1 * f(noise(rng)).low * decay(t, 0.45)))
    return out


def flute():
    rng, f, phase, out = random.Random(21), Filter(MIDDLE_C * 2, 3.0), 0.0, []
    for t in seconds(2.6):
        vibrato = 0.004 * math.sin(TAU * 5.1 * t) * min(1.0, max(0.0, t - 0.35) / 0.5)
        phase += MIDDLE_C * (1 + vibrato) / RATE
        level = min(1.0, t / 0.09) * min(1.0, (2.6 - t) / 0.35)
        breath = f(noise(rng)).band * (0.16 + 0.5 * decay(t, 0.05))
        out.append(level * (math.sin(TAU * phase) + 0.28 * math.sin(2 * TAU * phase) + 0.09 * math.sin(3 * TAU * phase) + breath))
    return out


def choir():
    """A voice-like pad: harmonics weighted by the resonances of an open "ah"."""
    rng = random.Random(22)
    formants = ((730, 90, 1.0), (1090, 110, 0.6), (2440, 160, 0.25), (3400, 220, 0.12))
    voices = [(rng.uniform(-0.004, 0.004), rng.uniform(4.6, 5.8), rng.random()) for _ in range(4)]
    length, out = 3.6, [0.0] * int(3.6 * RATE)
    for detune, wobble, start in voices:
        for h in range(1, 15):
            hz = MIDDLE_C * h * (1 + detune)
            weight = sum(level / (1 + ((hz - centre) / width) ** 2) for centre, width, level in formants) + 0.05 / h
            phase = start * h
            for i in range(len(out)):
                phase += hz * (1 + 0.0035 * math.sin(TAU * (wobble * i / RATE + start))) / RATE
                out[i] += weight * math.sin(TAU * phase)
    return [x * min(1.0, i / RATE / 0.35) * min(1.0, (length - i / RATE) / 0.9) for i, x in enumerate(out)]


def beat(bpm, bars, rows, swing=0.0):
    """A loop from the drum sounds above. rows: (sound, level, steps as text)."""
    step = 60 / bpm / 4
    out = [0.0] * round(bars * 16 * step * RATE)
    for name, level, steps in rows:
        generate, arguments = SOUNDS[name]
        hit = generate(*arguments)
        scale = level / max(abs(x) for x in hit)
        for n, mark in enumerate((steps * (bars * 16 // len(steps)))[:bars * 16]):
            if mark == ".":
                continue
            at = round((n + (swing if n % 2 else 0.0)) * step * RATE)
            gain = scale * (0.45 if mark == "o" else 1.0)
            for i, x in enumerate(hit):
                out[(at + i) % len(out)] += gain * x  # tails run over into the start, so that it loops
    return [math.tanh(x) for x in out]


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
    "Drums/Kick Long": (kick, (170, 47, 0.06, 1.7, 0.08)),
    "Drums/Kick Soft": (kick, (120, 52, 0.03, 0.4, 0.05)),
    "Drums/Snare Electro": (snare, (225, 1.1, 0.8, 0.4, 2600)),
    "Drums/Snap": (snap, ()),
    "Drums/Hat Tight": (metal, (420, 0.014, 0.09, 8200)),
    "Drums/Tambourine": (tambourine, ()),
    "Drums/Clave": (clave, ()),
    "Drums/Conga Low": (conga, (178,)),
    "Drums/Conga High": (conga, (262,)),
    "Drums/Zap": (zap, ()),
    "Effects/Riser": (sweep, (4.0, 300, 7500, True, 0.25)),
    "Effects/Fall": (sweep, (3.0, 6500, 180, False, 0.2)),
    "Effects/Whoosh": (whoosh, ()),
    "Effects/Impact": (impact, ()),
    "Nature/Rain": (rain, ()),
    "Nature/Birds": (birds, ()),
    "Nature/Water Drop": (water_drop, (620, 0.9)),
    "Nature/Bubbles": (bubbles, ()),
    "Nature/Wind Chimes": (chimes, ()),
    "Nature/Ocean Wave": (ocean, ()),
    "Melodic/Glass Bell C5": (partials, (3.0, ((1, 1, 0.9), (2.76, 0.5, 0.45), (5.4, 0.25, 0.2), (8.93, 0.12, 0.09)))),
    "Melodic/Marimba C5": (partials, (1.2, ((1, 1, 0.28), (3.93, 0.35, 0.07), (9.2, 0.15, 0.03)))),
    "Melodic/Soft Pluck C5": (pluck, ()),
    "Melodic/Warm Pad C5": (pad, ()),
    "Melodic/Kalimba C5": (partials, (1.8, ((1, 1, 0.5), (2.02, 0.12, 0.25), (5.9, 0.3, 0.06), (11.2, 0.12, 0.02)))),
    "Melodic/Music Box C5": (partials, (2.6, ((2, 1, 0.7), (4.0, 0.3, 0.4), (10.8, 0.25, 0.08), (17.5, 0.1, 0.03)))),
    "Melodic/Flute Breeze C5": (flute, ()),
    "Melodic/Choir Air C5": (choir, ()),
    "Loops/Meadow Beat 100 BPM": (beat, (100, 2, (("Drums/Kick Punch", 0.9, "x..o..x...x....."), ("Drums/Snare Crisp", 0.7, "....x..o....x..."),
                                                    ("Drums/Hat Closed", 0.35, "x.oxx.oxx.oxx.ox"), ("Drums/Shaker", 0.25, "oxoxoxoxoxoxoxox")), 0.16)),
    "Loops/Shore Groove 120 BPM": (beat, (120, 2, (("Drums/Kick Deep", 0.9, "x...x...x...x..."), ("Drums/Clap Bright", 0.55, "....x.......x..."),
                                                   ("Drums/Hat Open", 0.3, "..x...x...x...x."), ("Drums/Conga High", 0.45, "...o..x....x..o.x..o..x....x.oo."),
                                                   ("Drums/Conga Low", 0.45, "..o....x..o..x....o....x..o..x.x")))),
}


def write(name):
    generate, arguments = SOUNDS[name]
    samples = generate(*arguments)
    fade = 0 if name.startswith("Loops/") else min(len(samples), int(0.01 * RATE))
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
