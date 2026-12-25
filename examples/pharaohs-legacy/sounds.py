"""Synthesizes the instruments of "Pharaoh's Legacy" that Sonarium has no sound for: original work, no recordings."""
import math
import random
import struct
import wave

RATE = 44100
TAU = math.tau


def decay(t, time):
    return math.exp(-t / time)


class Resonator:
    """Two-pole filter; call with a sample, get the band around `hz`."""

    def __init__(self, hz, q):
        g = math.tan(math.pi * hz / RATE)
        self.g, self.k = g, 1 / q
        self.a = 1 / (1 + g * (g + self.k))
        self.s1 = self.s2 = 0.0

    def __call__(self, x):
        high = (x - (self.g + self.k) * self.s1 - self.s2) * self.a
        band = self.g * high + self.s1
        low = self.g * band + self.s2
        self.s1, self.s2 = self.g * high + band, self.g * band + low
        self.low, self.high = low, high
        return band * self.k


def string(hz, length, ring, bright, pick, seed):
    """A plucked string: a burst of noise that runs round a delay line and loses its overtones."""
    rng = random.Random(seed)
    period = RATE / hz - (1 - bright)  # the filter below delays a little too
    size = int(period - 0.1)
    fraction = period - size
    tune = (1 - fraction) / (1 + fraction)
    burst, last = [], 0.0
    for _ in range(size):
        last += 0.62 * (rng.uniform(-1, 1) - last)
        burst.append(last)
    gap = max(1, int(size * pick))
    line = [burst[i] - 0.9 * burst[i - gap] for i in range(size)]  # where the plectrum touches the string
    keep = 10 ** (-3 / (ring * hz))
    before = into = out = 0.0
    result = []
    for i in range(int(length * RATE)):
        x = line[i % size]
        soft = keep * (bright * x + (1 - bright) * before)
        before = x
        out = tune * soft + into - tune * out
        into = soft
        line[i % size] = out
        result.append(x)
    return result


def oud(hz, length, ring):
    """Two strings per note, not quite in tune nor in time, over a hollow body."""
    first, second = string(hz * 0.9988, length, ring, 0.55, 0.14, 1), string(hz * 1.0014, length, ring * 0.9, 0.52, 0.17, 2)
    late = int(0.005 * RATE)
    body = [Resonator(118, 3), Resonator(236, 4), Resonator(410, 3.5), Resonator(1150, 2)]
    rng, thump, top = random.Random(3), Resonator(320, 1.2), 0.0
    result = []
    for i, x in enumerate(first):
        t = i / RATE
        x += 0.85 * second[i - late] if i >= late else 0.0
        x += 0.9 * thump(rng.uniform(-1, 1)) * decay(t, 0.012)
        top += 0.5 * (x - top)  # skin and gut are darker than steel
        result.append((0.55 * top + 0.5 * body[0](x) + 0.8 * body[1](x) + 0.7 * body[2](x) + 0.35 * body[3](x)) * min(1, t * 900))
    return result


def ney(hz):
    """A reed flute: a breathy start, a hollow tone and a vibrato that comes slowly. The second half can be looped."""
    rng, air, breath = random.Random(4), Resonator(hz * 2.02, 5), Resonator(3100, 0.8)
    phase, drift, result = 0.0, 0.0, []
    levels = ((1, 1.0), (2, 0.62), (3, 0.34), (4, 0.10), (5, 0.07), (6, 0.025))
    for i in range(int(3.2 * RATE)):
        t = i / RATE
        swell = min(1.0, max(0.0, t - 0.25) / 0.6)
        drift += 0.0006 * (rng.uniform(-1, 1) - drift)
        vibrato = 0.0052 * swell * math.sin(TAU * 5 * t)
        phase += hz * (1 + vibrato + 0.03 * drift - 0.018 * decay(t, 0.035)) / RATE
        tone = sum(level * math.sin(TAU * phase * n) * (1 - 0.35 * decay(t, 0.05) * (n > 1)) for n, level in levels)
        noise = rng.uniform(-1, 1)
        wind = air(noise) * (0.42 + 1.6 * decay(t, 0.045)) + breath(noise) * (0.07 + 0.5 * decay(t, 0.03))
        result.append((tone * (1 + 0.10 * swell * math.sin(TAU * 5 * t + 1)) + wind) * min(1, t / 0.045))
    return result


def doum():
    """The open stroke in the middle of a darbuka."""
    rng, skin, phase, result = random.Random(5), Resonator(700, 1), 0.0, []
    for i in range(int(0.55 * RATE)):
        t = i / RATE
        phase += (112 + 46 * decay(t, 0.018)) / RATE
        result.append(math.sin(TAU * phase) * decay(t, 0.12) + 0.35 * math.sin(TAU * phase * 2.14) * decay(t, 0.04)
                      + 0.5 * skin(rng.uniform(-1, 1)) * decay(t, 0.007))
    return result


def rim(length, ring, dark, seed):
    """The strokes at the edge: tek with the strong hand, ka with the other."""
    rng, snap, result = random.Random(seed), Resonator(2900 * dark, 1.1), []
    modes = ((392, 0.5, 1.0), (838, 1.0, 0.8), (1290, 0.8, 0.6), (1874, 0.6, 0.42), (2710, 0.45, 0.3), (3890, 0.3, 0.2))
    for i in range(int(length * RATE)):
        t = i / RATE
        tone = sum(level * math.sin(TAU * hz * dark * t + n) * decay(t, ring * time) for n, (hz, level, time) in enumerate(modes))
        result.append((0.5 * tone + 1.5 * snap(rng.uniform(-1, 1)) * decay(t, 0.006)) * min(1, t * 4000))
    return result


def zill():
    """Finger cymbals."""
    modes = ((2790, 0.5, 0.5), (4310, 0.9, 0.42), (5630, 0.7, 0.3), (7420, 0.6, 0.2), (9180, 0.4, 0.12))
    return [sum(level * math.sin(TAU * hz * i / RATE) * decay(i / RATE, time) + 0.6 * level * math.sin(TAU * hz * 1.004 * i / RATE) * decay(i / RATE, time)
                for hz, level, time in modes) * min(1, i / 60) for i in range(int(1.3 * RATE))]


def desert_wind():
    rng, length = random.Random(6), 9.0
    low, high, result = Resonator(330, 1.6), Resonator(1240, 5), []
    for i in range(int(length * RATE)):
        t = i / RATE
        if i % 64 == 0:
            gust = 0.5 - 0.5 * math.cos(TAU * t / length)
            wander = 0.5 + 0.3 * math.sin(TAU * 0.31 * t) + 0.2 * math.sin(TAU * 0.83 * t + 1)
            for f, hz in ((low, 220 + 420 * gust * wander), (high, 700 + 1300 * gust * wander)):
                f.g = math.tan(math.pi * hz / RATE)
                f.a = 1 / (1 + f.g * (f.g + f.k))
        noise = rng.uniform(-1, 1)
        result.append((low(noise) + 0.5 * high(noise) * wander) * gust)
    return result


C4, C5 = 130.813, 261.626
SOUNDS = {"Oud C5": lambda: oud(C5, 2.2, 1.5), "Oud C4": lambda: oud(C4, 2.6, 2.0), "Ney C5": lambda: ney(C5), "Doum": doum,
          "Tek": lambda: rim(0.32, 0.085, 1.0, 7), "Ka": lambda: rim(0.26, 0.05, 0.86, 8), "Zill": zill, "Desert Wind": desert_wind}


def write(folder):
    folder.mkdir(parents=True, exist_ok=True)
    for name, make in SOUNDS.items():
        samples = make()
        fade = int(0.012 * RATE)
        for i in range(0 if name.startswith("Ney") else fade):
            samples[-1 - i] *= i / fade
        scale = 0.89 / max(abs(x) for x in samples)
        with wave.open(str(folder / f"{name}.wav"), "wb") as f:
            f.setnchannels(1)
            f.setsampwidth(2)
            f.setframerate(RATE)
            f.writeframes(b"".join(struct.pack("<h", round(x * scale * 32767)) for x in samples))
