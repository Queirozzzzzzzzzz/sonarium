"""Composes the demo song as a command script: assets/demo/demo-song.json.

The song uses only commands that any agent can call, so it also shows how a complete, editable
project is created programmatically. Run: python scripts/make_demo_song.py
"""
import json
import random
from pathlib import Path

STEP, BEAT, BAR = 240, 960, 3840
script = []
rng = random.Random(4)


def do(command, alias=None, **args):
    entry = {"command": command, "args": args}
    if alias:
        entry["as"] = alias
    script.append(entry)


def note(start, key, length, velocity):
    return {"start": int(start), "key": key, "length": int(length), "velocity": round(velocity, 3)}


def notes(pattern, channel, items):
    do("notes.add", pattern=f"${pattern}", channel=f"${channel}", notes=items)


do("project.set", title="Aqua Meadow", author="Sonarium", bpm=102, swing=0.16)

# Mixer
for alias, name, volume, pan in (("drums", "Drums", 0.55, 0), ("bass", "Bass", 1.0, 0), ("pads", "Pads", 0.9, 0),
                                 ("bells", "Bells", 0.75, -0.15), ("lead", "Lead", 0.95, 0.12), ("air", "Atmosphere", 0.36, 0)):
    do("mixer.add", alias, name=name)
    do("mixer.set", track=f"${alias}", volume=volume, pan=pan)
do("effect.add", track="$drums", type="compressor", params={"threshold": -16, "ratio": 3, "attack": 12, "release": 90, "makeup": 2})
do("effect.add", track="$drums", type="reverb", params={"size": 0.35, "damping": 0.6, "mix": 0.08})
do("effect.add", track="$bass", type="saturator", params={"drive": 7, "tone": 5000, "output": -2, "mix": 0.5})
do("effect.add", track="$pads", type="chorus", params={"rate": 0.35, "depth": 0.35, "mix": 0.45})
do("effect.add", track="$pads", type="reverb", params={"size": 0.85, "damping": 0.3, "mix": 0.38})
do("effect.add", track="$bells", type="delay", params={"division": "1/8 D", "feedback": 0.45, "mix": 0.32, "highCut": 5000})
do("effect.add", track="$bells", type="reverb", params={"size": 0.75, "damping": 0.35, "mix": 0.3})
do("effect.add", track="$lead", type="delay", params={"division": "1/4", "feedback": 0.35, "mix": 0.22})
do("effect.add", track="$lead", type="reverb", params={"size": 0.7, "mix": 0.24})
do("effect.add", track="$master", type="eq", params={"lowCut": 28, "midFreq": 320, "midGain": -1.5, "midQ": 0.7, "highFreq": 9000, "highGain": 1.5})
do("effect.add", track="$master", type="limiter", params={"gain": 4, "ceiling": -0.8, "release": 120})

# Channels
for alias, name, sample, volume, pan in (("kick", "Kick", "Drums/Kick Deep.wav", 0.95, 0), ("clap", "Clap", "Drums/Clap Bright.wav", 0.5, 0),
                                         ("hat", "Hat", "Drums/Hat Closed.wav", 0.32, 0.2), ("openhat", "Open hat", "Drums/Hat Open.wav", 0.24, 0.2),
                                         ("shaker", "Shaker", "Drums/Shaker.wav", 0.4, -0.35), ("tom", "Tom", "Drums/Tom High.wav", 0.55, -0.2)):
    do("channel.add", alias, instrument="sampler", name=name, sample=f"factory:{sample}", volume=volume, pan=pan, mixerTrack="$drums",
       **({"cutGroup": 1} if "hat" in alias else {}))  # the closed hat ends the open one
do("channel.add", "sub", instrument="synth", name="Bass", volume=1.2, mixerTrack="$bass", params={
    "osc1Wave": "Triangle", "osc2Wave": "Saw", "osc2Octave": 0, "oscMix": 0.28, "osc2Detune": 4, "cutoff": 520, "resonance": 0.2,
    "envAmount": 1.6, "filterDecay": 260, "filterSustain": 0.2, "attack": 3, "decay": 500, "sustain": 0.75, "release": 90})
do("channel.add", "pad", instrument="synth", name="Sky Pad", volume=0.85, mixerTrack="$pads", params={
    "osc1Wave": "Saw", "osc2Wave": "Saw", "osc2Octave": 1, "oscMix": 0.3, "osc2Detune": 9, "unison": 5, "spread": 18, "cutoff": 1500,
    "resonance": 0.12, "attack": 700, "decay": 2000, "sustain": 0.85, "release": 1600, "lfoRate": 0.2, "lfoCutoff": 0.4})
do("channel.add", "bell", instrument="sampler", name="Glass Bell", sample="factory:Melodic/Glass Bell C5.wav", volume=0.6, mixerTrack="$bells")
do("channel.add", "marimba", instrument="sampler", name="Marimba", sample="factory:Melodic/Marimba C5.wav", volume=0.7, pan=0.2, mixerTrack="$bells")
do("channel.add", "whistle", instrument="synth", name="Breeze Lead", volume=1.0, mixerTrack="$lead", params={
    "osc1Wave": "Sine", "osc2Wave": "Triangle", "osc2Octave": 1, "oscMix": 0.22, "noise": 0.03, "cutoff": 5000, "attack": 25, "decay": 600,
    "sustain": 0.7, "release": 280, "lfoRate": 5.2, "lfoPitch": 9})

# Harmony: Dmaj9 | Bm9 | Gmaj9 | A6sus  (FL numbering: 60 = C5)
CHORDS = [(38, (54, 57, 61, 64)), (35, (54, 57, 61, 62)), (31, (54, 57, 59, 62)), (33, (52, 57, 59, 64))]

for alias, name, bars in (("pChords", "Chords", 4), ("pBass", "Bass line", 4), ("pArp", "Bell arpeggio", 4), ("pMarimba", "Marimba", 4),
                          ("pMelodyA", "Melody A", 4), ("pMelodyB", "Melody B", 4), ("pBeat", "Beat", 1), ("pLight", "Light beat", 1), ("pFill", "Fill", 1)):
    do("pattern.add", alias, name=name, steps=bars * 16)
do("pattern.remove", pattern="$pattern")

pad, bass, arp, marimba = [], [], [], []
for bar, (root, chord) in enumerate(CHORDS):
    at = bar * BAR
    pad += [note(at, key + 12, BAR - 60, 0.62) for key in chord]
    for step, length, offset, velocity in ((0, 3, 0, 0.85), (3, 2, 0, 0.7), (6, 3, 12, 0.72), (10, 2, 0, 0.78), (12, 2, 7, 0.7), (14, 2, 12, 0.66)):
        bass.append(note(at + step * STEP, root + 12 + offset, length * STEP - 50, velocity))
    order = (0, 2, 1, 3, 2, 0, 3, 1)
    for i in range(8):
        key = chord[order[i]] + (24 if i % 4 == 3 else 12)
        arp.append(note(at + i * 2 * STEP, key + 12, 2 * STEP, 0.5 + 0.22 * (i % 4 == 0) + rng.uniform(-0.05, 0.05)))
    for step in (0, 3, 6, 8, 11, 14):
        marimba.append(note(at + step * STEP, chord[(step * 3 + bar) % 4] + 12, STEP, 0.55 + rng.uniform(-0.1, 0.12)))
notes("pChords", "pad", pad)
notes("pBass", "sub", bass)
notes("pArp", "bell", arp)
notes("pMarimba", "marimba", marimba)

# (bar, step, key, length in steps, velocity)
A = [(0, 0, 78, 6, .8), (0, 6, 76, 2, .65), (0, 8, 73, 4, .7), (0, 12, 74, 4, .7), (1, 0, 71, 8, .75), (1, 10, 73, 2, .6), (1, 12, 74, 4, .7),
     (2, 0, 76, 6, .8), (2, 6, 74, 2, .6), (2, 8, 71, 6, .7), (2, 14, 69, 2, .55), (3, 0, 71, 6, .75), (3, 8, 69, 8, .65)]
B = [(0, 0, 81, 4, .85), (0, 4, 78, 4, .7), (0, 8, 81, 2, .7), (0, 10, 83, 6, .85), (1, 0, 81, 4, .75), (1, 4, 78, 2, .6), (1, 6, 76, 2, .6), (1, 8, 74, 8, .75),
     (2, 0, 78, 4, .8), (2, 4, 76, 4, .7), (2, 8, 74, 4, .7), (2, 12, 71, 4, .65), (3, 0, 73, 6, .75), (3, 6, 74, 2, .6), (3, 8, 76, 8, .75)]
for pattern, melody in (("pMelodyA", A), ("pMelodyB", B)):
    notes(pattern, "whistle", [note(b * BAR + s * STEP, k, n * STEP - 30, v) for b, s, k, n, v in melody])


def hits(pattern, channel, steps, velocity=0.85, vary=0.0):
    notes(pattern, channel, [note(s * STEP, 60, STEP, min(1, velocity + rng.uniform(-vary, vary))) for s in steps])


hits("pBeat", "kick", (0, 6, 8, 11), 0.92)
hits("pBeat", "clap", (4, 12), 0.85)
hits("pBeat", "hat", (0, 2, 3, 6, 7, 8, 10, 14, 15), 0.7, 0.18)
hits("pBeat", "openhat", (12,), 0.75)
hits("pBeat", "shaker", range(0, 16, 2), 0.6, 0.12)
hits("pLight", "kick", (0, 8), 0.75)
hits("pLight", "shaker", range(16), 0.5, 0.15)
hits("pFill", "kick", (0, 6, 8), 0.92)
hits("pFill", "clap", (4, 12, 14, 15), 0.8, 0.1)
hits("pFill", "hat", (0, 2, 6, 8, 10), 0.7, 0.15)
notes("pFill", "tom", [note(s * STEP, 64 - 2 * i, STEP, 0.8) for i, s in enumerate((9, 10, 11, 13))])

# Arrangement
for n, name in enumerate(("Beat", "Bass", "Chords", "Bells", "Marimba", "Melody", "Atmosphere", "Automation"), 1):
    do("track.set", track=f"$track{n}", name=name)
do("track.set", track="$track7", mixerTrack="$air")

clips = []


def place(source, track, bars, length=4, kind="pattern", **extra):
    clips.extend({"kind": kind, "source": f"${source}", "track": f"$track{track}", "start": int(b * BAR), "length": int(length * BAR), **extra} for b in bars)


place("pChords", 3, range(0, 32, 4))
place("pArp", 4, (4, 8, 12, 20, 24))
place("pMarimba", 5, (12, 16, 24))
place("pBass", 2, (8, 12, 16, 24))
place("pLight", 1, (4, 20))
place("pBeat", 1, (8,), 7)
place("pFill", 1, (15, 23, 27), 1)
place("pBeat", 1, (16,), 4)
place("pBeat", 1, (24,), 3)
place("pMelodyA", 6, (8, 24))
place("pMelodyB", 6, (12, 16))
do("sample.add", "ocean", path="factory:Nature/Ocean Wave.wav")
do("sample.add", "chimes", path="factory:Nature/Wind Chimes.wav")
do("sample.add", "bubbles", path="factory:Nature/Bubbles.wav")
place("ocean", 7, (0, 2.5, 20, 28, 30), 2.4, "audio", gain=0.8)
place("chimes", 7, (3.5, 7.5, 19.5, 27.75), 1.4, "audio", gain=0.6)
place("bubbles", 7, (1.5, 21.5), 0.7, "audio", gain=0.5)
do("clips.add", clips=clips)

do("automation.add", "sweep", target="$pad.device", param="cutoff", points=[
    {"tick": 0, "value": 0.38}, {"tick": 8 * BAR, "value": 0.68, "curve": 0.3}, {"tick": 20 * BAR, "value": 0.66},
    {"tick": 22 * BAR, "value": 0.5}, {"tick": 24 * BAR, "value": 0.7}, {"tick": 32 * BAR, "value": 0.4}])
do("automation.add", "fade", target="$master", param="volume", points=[{"tick": 0, "value": 0.7}, {"tick": 2 * BAR, "value": 0.7, "curve": 0.2}, {"tick": 4 * BAR, "value": 0}])
do("clips.add", clips=[{"kind": "automation", "source": "$sweep", "track": "$track8", "start": 0, "length": 32 * BAR},
                       {"kind": "automation", "source": "$fade", "track": "$track9", "start": 28 * BAR, "length": 4 * BAR}])

target = Path(__file__).resolve().parent.parent / "assets" / "demo" / "demo-song.json"
target.write_text("[\n" + ",\n".join(json.dumps(entry) for entry in script) + "\n]\n", encoding="utf-8")
print(f"{len(script)} commands")
