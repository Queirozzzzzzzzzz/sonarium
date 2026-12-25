"""Writes the starting points of File > New from template: assets/templates/template-*.json.

Each one is a script of ordinary commands, like the demo song: a mixed set of instruments, a few patterns
and eight bars in the playlist to build on. Run: python scripts/make_templates.py
"""
import json
import random
from pathlib import Path

STEP, BAR = 240, 3840
ASSETS = Path(__file__).resolve().parent.parent / "assets"
PRESETS = json.loads((ASSETS / "presets" / "presets.json").read_text(encoding="utf-8"))


class Template:
    def __init__(self, bpm, swing=0.0):
        self.script, self.clips, self.tracks = [], [], 0
        self.random = random.Random(7)
        self.do("project.set", bpm=bpm, swing=swing)

    def do(self, command, alias=None, **args):
        self.script.append({"command": command, "args": args} | ({"as": alias} if alias else {}))

    def insert(self, alias, name, volume, *effects, pan=0):
        self.do("mixer.add", alias, name=name)
        self.do("mixer.set", track=f"${alias}", volume=volume, pan=pan)
        self.effects(alias, *effects)

    def effects(self, insert, *effects):
        """Effects are (type, preset or parameters[, alias])."""
        for kind, setup, *alias in effects:
            self.do("effect.add", *alias, track=f"${insert}", type=kind, params=self.preset(kind, setup))

    def preset(self, kind, setup):
        return next(p["params"] for p in PRESETS[kind] if p["name"] == setup) if isinstance(setup, str) else setup

    def drum(self, alias, name, sample, insert, volume, pan=0, **more):
        self.do("channel.add", alias, instrument="sampler", name=name, sample=f"factory:Drums/{sample}.wav", volume=volume, pan=pan, mixerTrack=f"${insert}", **more)

    def instrument(self, alias, name, kind, setup, insert, volume, **more):
        self.do("channel.add", alias, instrument=kind, name=name, volume=volume, mixerTrack=f"${insert}", params=self.preset(kind, setup) | more)

    def pattern(self, alias, name, bars=1):
        self.do("pattern.add", alias, name=name, steps=bars * 16)

    def notes(self, pattern, channel, items, vary=0.04):
        """Notes are (step, key, length in steps, velocity)."""
        self.do("notes.add", pattern=f"${pattern}", channel=f"${channel}", notes=[
            {"start": round(s * STEP), "key": k, "length": round(n * STEP), "velocity": round(min(1, max(0.05, v + self.random.uniform(-vary, vary))), 3)} for s, k, n, v in items])

    def hits(self, pattern, channel, steps, velocity, vary=0.05):
        self.notes(pattern, channel, [(s, 60, 1, velocity) for s in steps], vary)

    def lane(self, name, source, bars, length, kind="pattern", mixer=None, **extra):
        self.tracks += 1
        self.do("track.set", track=f"$track{self.tracks}", name=name, **({"mixerTrack": f"${mixer}"} if mixer else {}))
        self.also(source, bars, length, kind, **extra)

    def also(self, source, bars, length, kind="pattern", **extra):
        self.clips += [{"kind": kind, "source": f"${source}", "track": f"$track{self.tracks}", "start": round(b * BAR), "length": round(length * BAR), **extra} for b in bars]

    def write(self, name):
        self.do("pattern.remove", pattern="$pattern")  # the empty one that every project starts with
        self.do("clips.add", clips=self.clips)
        self.do("project.set", loopStart=0, loopEnd=8 * BAR, loopEnabled=True)
        target = ASSETS / "templates" / f"template-{name}.json"
        target.write_text("[\n" + ",\n".join(json.dumps(entry) for entry in self.script) + "\n]\n", encoding="utf-8")
        print(target.name, len(self.script), "commands")


SAFE = ("limiter", {"gain": 5, "ceiling": -0.8, "release": 120})


def lofi():
    t = Template(78, 0.32)
    t.insert("drums", "Drums", 0.46, ("lofi", "Old sampler"), ("compressor", "Gentle"))
    t.insert("bass", "Bass", 0.66, ("saturator", "Warmth"))
    t.insert("keys", "Keys", 0.8, ("eq", "Warm"), ("chorus", "Wide and slow"), ("reverb", "Small room"))
    t.insert("lead", "Melody", 0.72, ("delay", "Dotted eighth"), ("reverb", "Hall"))
    t.insert("air", "Atmosphere", 0.26)
    t.effects("master", ("eq", {"lowCut": 30, "highFreq": 9000, "highGain": -2}), SAFE)
    t.drum("kick", "Kick", "Kick Soft", "drums", 0.95)
    t.drum("snare", "Snare", "Snare Soft", "drums", 0.6)
    t.drum("hat", "Hat", "Hat Tight", "drums", 0.32, 0.15)
    t.drum("rim", "Rim", "Rim", "drums", 0.3, -0.25)
    t.instrument("bassline", "Bass", "synth", "Round Bass", "bass", 1.0)
    t.instrument("piano", "Electric piano", "fm", "Electric Piano", "keys", 1.0)
    t.instrument("melody", "Music box", "fm", "Music Box", "lead", 1.0)

    t.pattern("beat", "Beat")
    t.hits("beat", "kick", (0, 7, 10), 0.85)
    t.hits("beat", "snare", (4, 12), 0.75)
    t.hits("beat", "hat", range(0, 16, 2), 0.55, 0.15)
    t.hits("beat", "rim", (15,), 0.5)
    chords = [(38, (57, 60, 64, 65)), (43, (57, 59, 64, 65)), (36, (55, 59, 62, 64)), (45, (55, 60, 61, 64))]  # Dm9 G13 Cmaj9 A7
    t.pattern("harmony", "Chords", 4)
    t.pattern("low", "Bass line", 4)
    for bar, (root, chord) in enumerate(chords):
        at = bar * 16
        t.notes("harmony", "piano", [(at + i * 0.08, k, 10, 0.85) for i, k in enumerate(chord)] + [(at + 10 + i * 0.08, k, 6, 0.65) for i, k in enumerate(chord)])
        t.notes("low", "bassline", [(at, root, 5, 0.8), (at + 7, root, 2, 0.65), (at + 10, root + 7 if root < 43 else root - 5, 4, 0.7)])
    t.pattern("tune", "Melody", 4)
    t.notes("tune", "melody", [(2, 76, 2, .7), (4, 77, 2, .6), (6, 81, 5, .75), (18, 79, 2, .65), (20, 76, 2, .6), (22, 74, 6, .7),
                                (34, 71, 2, .6), (36, 74, 2, .6), (38, 79, 5, .75), (50, 76, 2, .65), (52, 73, 2, .6), (54, 69, 6, .65)])
    t.do("sample.add", "rain", path="factory:Nature/Rain.wav")
    t.lane("Beat", "beat", (0,), 8)
    t.lane("Bass", "low", (0, 4), 4)
    t.lane("Chords", "harmony", (0, 4), 4)
    t.lane("Melody", "tune", (4,), 4)
    t.lane("Rain", "rain", (0, 2, 4, 6), 2, "audio", "air", gain=0.6)
    t.write("lofi")


def house():
    t = Template(124)
    t.insert("beat", "Kick", 0.42, ("eq", {"lowCut": 28}))
    t.insert("drums", "Drums", 1.0, ("compressor", "Gentle"), ("reverb", "Small room"))
    t.insert("bass", "Bass", 0.75, ("compressor", {"threshold": -26, "ratio": 4, "attack": 1, "release": 130, "makeup": 3}, "duckBass"))
    t.insert("stabs", "Chords", 0.8, ("delay", "Dotted eighth"), ("reverb", "Plate"), ("compressor", {"threshold": -26, "ratio": 4, "attack": 1, "release": 180, "makeup": 5}, "duckChords"))
    t.insert("lead", "Lead", 1.0, ("delay", "Quarter echo"), ("reverb", "Hall"))
    t.do("device.set", device="$duckBass", sidechain="$beat")
    t.do("device.set", device="$duckChords", sidechain="$beat")
    t.effects("master", ("eq", {"lowCut": 28, "highFreq": 9500, "highGain": 1}), SAFE)
    t.drum("kick", "Kick", "Kick Punch", "beat", 0.95)
    t.drum("clap", "Clap", "Clap Bright", "drums", 0.6)
    t.drum("hat", "Closed hat", "Hat Closed", "drums", 0.3, 0.15, cutGroup=1)
    t.drum("open", "Open hat", "Hat Open", "drums", 0.35, -0.1, cutGroup=1)
    t.drum("shaker", "Shaker", "Shaker", "drums", 0.35, 0.3)
    t.instrument("bassline", "Bass", "synth", "Round Bass", "bass", 1.0)
    t.instrument("chord", "Chords", "synth", "Trance Stack", "stabs", 1.0)
    t.instrument("pluck", "Pluck", "synth", "Dew Pluck", "lead", 1.0)

    t.pattern("four", "Beat")
    t.hits("four", "kick", (0, 4, 8, 12), 0.95, 0)
    t.hits("four", "clap", (4, 12), 0.8)
    t.hits("four", "open", (2, 6, 10, 14), 0.75)
    t.hits("four", "hat", (0, 1, 3, 4, 5, 7, 8, 9, 11, 12, 13, 15), 0.55, 0.12)
    t.hits("four", "shaker", range(0, 16, 2), 0.5, 0.1)
    t.pattern("intro", "Kick and hats")
    t.hits("intro", "kick", (0, 4, 8, 12), 0.95, 0)
    t.hits("intro", "open", (2, 6, 10, 14), 0.7)
    chords = [(33, (57, 60, 64, 67)), (41, (57, 60, 64, 65)), (36, (55, 59, 60, 64)), (31, (55, 59, 62, 64))]  # Am7 Fmaj7 Cmaj7 G6
    t.pattern("low", "Bass line", 4)
    t.pattern("harmony", "Chords", 4)
    t.pattern("tune", "Pluck", 4)
    for bar, (root, chord) in enumerate(chords):
        at = bar * 16
        t.notes("low", "bassline", [(at + s, root + o, 1.6, v) for s, o, v in ((2, 0, .85), (6, 0, .8), (9, 12, .6), (10, 0, .85), (14, 0, .8), (15, 7, .6))])
        t.notes("harmony", "chord", [(at + s, k, n, 0.8) for s, n in ((0, 2), (3, 2), (6, 4), (11, 3)) for k in chord])
        t.notes("tune", "pluck", [(at + s, chord[i] + 12, 1, 0.85) for s, i in ((0, 0), (2, 2), (3, 1), (5, 3), (8, 2), (10, 1), (11, 3), (14, 2))])
    t.lane("Beat", "intro", (0,), 2)
    t.also("four", (2,), 6)
    t.lane("Bass", "low", (0, 4), 4)
    t.lane("Chords", "harmony", (0, 4), 4)
    t.lane("Pluck", "tune", (4,), 4)
    t.write("house")


def ambient():
    t = Template(70)
    t.insert("space", "Space", 0.55, ("reverb", {"size": 0.95, "damping": 0.4, "preDelay": 40, "mix": 1}))
    t.insert("pads", "Pads", 0.8, ("chorus", "Shimmer"), ("filter", "Slow sweep"))
    t.insert("bells", "Bells", 0.8, ("delay", "Dotted eighth"))
    t.insert("bass", "Deep", 0.45)
    t.insert("air", "Nature", 0.3)
    for insert, amount in (("pads", 0.4), ("bells", 0.5), ("air", 0.25)):
        t.do("mixer.send", track=f"${insert}", target="$space", amount=amount)
    t.effects("master", ("eq", {"lowCut": 30}), SAFE)
    t.instrument("pad", "Sky pad", "synth", "Sky Pad", "pads", 1.0)
    t.instrument("ice", "Ice pad", "fm", "Ice Pad", "pads", 0.7)
    t.instrument("harp", "Water harp", "fm", "Water Harp", "bells", 1.0)
    t.instrument("bell", "Crystal bells", "fm", "Crystal Bells", "bells", 0.6)
    t.instrument("low", "Deep sub", "synth", "Deep Sub", "bass", 0.7, attack=300, release=900)

    chords = [(36, (55, 60, 62, 67)), (45, (57, 60, 64, 71)), (41, (57, 60, 65, 67)), (43, (55, 59, 62, 69))]  # Cadd9 Am9 Fadd9 Gadd9
    t.pattern("harmony", "Pads", 8)
    t.pattern("tune", "Harp", 8)
    t.pattern("sparks", "Bells", 8)
    for i, (root, chord) in enumerate(chords):
        at = i * 32
        t.notes("harmony", "pad", [(at, k, 31, 0.6) for k in chord])
        t.notes("harmony", "ice", [(at + 8, chord[-1] + 12, 22, 0.45)])
        t.notes("harmony", "low", [(at, root, 30, 0.7)])
        t.notes("tune", "harp", [(at + s, chord[k] + 12, 4, v) for s, k, v in ((0, 0, .65), (3, 1, .5), (6, 2, .55), (10, 3, .65), (16, 2, .5), (19, 1, .45), (22, 3, .6))])
        t.notes("sparks", "bell", [(at + 13, chord[3] + 24, 4, 0.5), (at + 28, chord[1] + 24, 4, 0.4)])
    t.do("sample.add", "waves", path="factory:Nature/Ocean Wave.wav")
    t.do("sample.add", "chimes", path="factory:Nature/Wind Chimes.wav")
    t.lane("Pads", "harmony", (0,), 8)
    t.lane("Harp", "tune", (0,), 8)
    t.lane("Bells", "sparks", (0,), 8)
    t.lane("Ocean", "waves", (0, 2, 4, 6), 2, "audio", "air", gain=0.7)
    t.lane("Chimes", "chimes", (3.5, 7), 1, "audio", "air", gain=0.5)
    t.write("ambient")


def drumAndBass():
    t = Template(174)
    t.insert("drums", "Drums", 0.4, ("compressor", "Drum punch"), ("saturator", "Warmth"))
    t.insert("sub", "Sub", 0.75, ("compressor", {"threshold": -24, "ratio": 3, "attack": 1, "release": 90}, "duck"), ("stereo", "Mono"))
    t.insert("growl", "Growl", 0.65, ("eq", "Low cut"), ("stereo", {"width": 0.7, "monoBelow": 120}))
    t.insert("pads", "Strings", 0.65, ("eq", "Low cut"), ("reverb", "Hall"))
    t.insert("lead", "Keys", 0.75, ("delay", "Dotted eighth"), ("reverb", "Plate"))
    t.do("device.set", device="$duck", sidechain="$drums")
    t.effects("master", ("eq", {"lowCut": 28, "highFreq": 9500, "highGain": 1}), SAFE)
    t.drum("kick", "Kick", "Kick Punch", "drums", 0.95)
    t.drum("snare", "Snare", "Snare Crisp", "drums", 0.75)
    t.drum("hat", "Hat", "Hat Tight", "drums", 0.35, 0.15)
    t.drum("ride", "Ride", "Ride", "drums", 0.25, -0.2)
    t.instrument("low", "Sub", "synth", "Deep Sub", "sub", 1.0)
    t.instrument("reese", "Growl bass", "fm", "Growl Bass", "growl", 0.8)
    t.instrument("strings", "Strings", "synth", "Warm Strings", "pads", 0.75)
    t.instrument("keys", "Water keys", "synth", "Water Keys", "lead", 0.85)

    t.pattern("two", "Two-step", 2)
    t.hits("two", "kick", (0, 10, 16, 26, 29), 0.95, 0.03)
    t.hits("two", "snare", (4, 12, 20, 28), 0.88, 0.03)
    t.hits("two", "snare", (7, 23, 25), 0.28, 0.04)
    t.hits("two", "hat", range(0, 32, 2), 0.6, 0.15)
    t.hits("two", "ride", range(0, 32, 4), 0.55)
    chords = [(29, (56, 60, 63, 65)), (37, (56, 60, 61, 65)), (32, (56, 60, 63, 67)), (39, (55, 58, 63, 65))]  # Fm7 Dbmaj7 Abmaj7 Eb
    t.pattern("bassline", "Bass line", 4)
    t.pattern("harmony", "Strings", 4)
    t.pattern("tune", "Keys", 4)
    for bar, (root, chord) in enumerate(chords):
        at = bar * 16
        t.notes("bassline", "low", [(at, root, 6, 0.85), (at + 7, root, 2, 0.7), (at + 10, root, 5, 0.8)])
        t.notes("bassline", "reese", [(at, root + 12, 3, 0.7), (at + 7, root + 12, 2, 0.6), (at + 10, root + 24, 1, 0.55), (at + 12, root + 12, 3, 0.65)])
        t.notes("harmony", "strings", [(at, k, 15.5, 0.55) for k in chord])
        t.notes("tune", "keys", [(at + s, chord[k] + 12, 2, 0.6) for s, k in ((0, 3), (3, 2), (6, 1), (10, 2), (13, 0))])
    t.lane("Drums", "two", (0,), 8)
    t.lane("Bass", "bassline", (0, 4), 4)
    t.lane("Strings", "harmony", (0, 4), 4)
    t.lane("Keys", "tune", (4,), 4)
    t.write("drum-and-bass")


lofi()
house()
ambient()
drumAndBass()
