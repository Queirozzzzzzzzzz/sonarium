"""Composes "Pharaoh's Legacy" with SonariumCli: dark cinematic trap, 145 BPM, D Phrygian dominant, 96 bars.

    python compose.py             writes script.json, the sounds, the lyrics, the project and the MIDI file
    python compose.py --audio     also renders the instrumental, the version with the vocal guide, and the stems (export/)

Everything musical goes through script.json, an ordinary Sonarium command script; see docs/AI_COMPOSITION.md.
Other programs than Python can write such a file just as well.
"""
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import lyrics
import sounds

HERE = Path(__file__).resolve().parent
CLI = Path(os.environ.get("SONARIUM_CLI", HERE.parents[1] / "build/release/SonariumCli_artefacts/Release/SonariumCli.exe"))
TITLE = "Pharaoh's Legacy"
BPM, BAR, BARS = 145, 3840, 96
script = []


def do(command, alias=None, **args):
    script.append([command, args, alias] if alias else [command, args])


def pattern(alias, name, bars, *parts):
    do("pattern.write", alias, name=name, bars=bars, parts=[{"channel": f"${channel}", kind: text, **more} for channel, kind, text, more in parts])


def part(channel, text, **more):
    return channel, "notes", " ".join(text.split()), more


def hits(channel, text, **more):
    return channel, "steps", "".join(text.split()), more


# ---- Song and mixer ----------------------------------------------------------------------------

do("project.set", title=TITLE, author="Sonarium", bpm=BPM, key="D", scale="Phrygian dominant", swing=0.06)


def bus(alias, name, volume, *effects, pan=0, **more):
    do("mixer.add", alias, name=name, volume=volume, pan=pan, effects=[{"type": kind, "params": params} for kind, params in effects], **more)


bus("hall", "Hall", 0.55, ("reverb", dict(size=0.86, damping=0.45, preDelay=28, lowCut=260, mix=1)), ("eq", dict(lowCut=240, highCut=8500)))
bus("kickBus", "Kick", 0.86, ("eq", dict(lowCut=32, midFreq=320, midGain=-3, highMidFreq=3600, highMidGain=3)), ("saturator", dict(drive=4, output=-2, mix=0.5)))
bus("subBus", "808", 1.1, ("saturator", dict(drive=16, tone=4200, output=-5, mix=0.65)), ("eq", dict(lowCut=28, midFreq=700, midGain=2.5)),
    ("compressor", dict(threshold=-25, ratio=5, attack=0.5, release=110)), ("stereo", dict(monoBelow=160)))
bus("snareBus", "Snare and clap", 0.66, ("eq", dict(lowCut=130, midFreq=210, midGain=1.5, highFreq=7500, highGain=2)), ("compressor", dict(threshold=-14, ratio=3, attack=14, release=90, makeup=1.5)))
bus("hatBus", "Hats", 1.05, ("eq", dict(lowCut=600, highFreq=10000, highGain=2)), pan=0.06)
bus("percBus", "Darbuka", 0.75, ("eq", dict(lowCut=135, highMidFreq=2600, highMidGain=1.5)), ("compressor", dict(threshold=-18, ratio=2.5, attack=15, release=80, makeup=1)))
bus("oudBus", "Oud", 0.74, ("eq", dict(lowCut=110, midFreq=380, midGain=-2, highMidFreq=2800, highMidGain=3)), ("compressor", dict(threshold=-20, ratio=2.5, attack=18, release=140, makeup=2)),
    ("delay", dict(division="1/8 D", feedback=0.28, mix=0.13, highCut=3800)))
bus("neyBus", "Ney flute", 0.5, ("eq", dict(lowCut=220, highMidFreq=2600, highMidGain=-1.5)), ("delay", dict(division="1/4", feedback=0.35, mix=0.2, highCut=3600)), pan=-0.1)
bus("padBus", "Pads", 0.95, ("eq", dict(lowCut=170, midFreq=420, midGain=-3)), ("chorus", dict(rate=0.3, depth=0.35, mix=0.4)))
bus("stringBus", "Strings", 1.0, ("eq", dict(lowCut=150, midFreq=450, midGain=-2, highFreq=7000, highGain=1.5)), pan=0.08)
bus("brassBus", "Brass", 1.0, ("eq", dict(lowCut=180, midFreq=500, midGain=-1.5)), ("saturator", dict(drive=5, output=-2, mix=0.4)))
bus("fxBus", "Transitions", 0.42, ("eq", dict(lowCut=60)))
bus("voxBus", "Vocal guide", 0.7, ("eq", dict(lowCut=150)))
do("device.set", device="$subBus.effect3", sidechain="$kickBus")  # every kick pushes the 808 aside
for source, amount in dict(snareBus=0.16, percBus=0.2, oudBus=0.27, neyBus=0.42, padBus=0.3, stringBus=0.34, brassBus=0.36, fxBus=0.3, voxBus=0.18, hatBus=0.05).items():
    do("mixer.send", track=f"${source}", target="$hall", amount=amount)
do("effect.add", "masterEq", track="$master", type="eq", params=dict(lowCut=27, midFreq=300, midGain=-1.2, highFreq=8000, highGain=2.5))
do("effect.add", "masterGlue", track="$master", type="compressor", params=dict(threshold=-12, ratio=1.8, attack=30, release=180, makeup=0.5))
do("effect.add", "masterLimit", track="$master", type="limiter", params=dict(gain=1.2, ceiling=-0.8, release=90))

# ---- Instruments -------------------------------------------------------------------------------


def sampler(alias, name, sample, bus_name, volume, pan=0, params=None, **more):
    do("channel.add", alias, instrument="sampler", name=name, sample=sample, volume=volume, pan=pan, mixerTrack=f"${bus_name}", **({"params": params} if params else {}), **more)


def synth(alias, name, bus_name, volume, params, instrument="synth", pan=0):
    do("channel.add", alias, instrument=instrument, name=name, volume=volume, pan=pan, mixerTrack=f"${bus_name}", params=params)


sampler("kick", "Kick", "factory:Drums/Kick Punch.wav", "kickBus", 0.95)
synth("sub", "808", "subBus", 1.0, dict(osc1Wave="Sine", osc2Wave="Saw", osc2Octave=0, osc2Detune=0, oscMix=0.26, cutoff=900, resonance=0.05, envAmount=1.5, filterDecay=180, filterSustain=0,
                                        attack=1, decay=2600, sustain=0.35, release=90, drive=0.12, gain=11, mono="On", glide=85))
sampler("snare", "Snare", "factory:Drums/Snare Crisp.wav", "snareBus", 0.75)
sampler("clap", "Clap", "factory:Drums/Clap Bright.wav", "snareBus", 0.6)
sampler("rimshot", "Rim", "factory:Drums/Rim.wav", "snareBus", 0.4, pan=0.3)
sampler("hat", "Hat", "factory:Drums/Hat Tight.wav", "hatBus", 0.7, cutGroup=1)
sampler("openhat", "Open hat", "factory:Drums/Hat Open.wav", "hatBus", 0.42, cutGroup=1, params=dict(oneShot="Off", decay=260, sustain=0, release=60))
sampler("doum", "Doum", "samples/Doum.wav", "percBus", 0.85)
sampler("tek", "Tek", "samples/Tek.wav", "percBus", 0.62, pan=0.22)
sampler("ka", "Ka", "samples/Ka.wav", "percBus", 0.45, pan=-0.28)
sampler("riq", "Riq", "factory:Drums/Tambourine.wav", "percBus", 0.26, pan=-0.4)
sampler("zill", "Zill", "samples/Zill.wav", "percBus", 0.16, pan=0.45)
pluck = dict(oneShot="Off", decay=2200, sustain=0.6, release=160)
sampler("oud", "Oud", "samples/Oud C5.wav", "oudBus", 0.95, params=pluck)
sampler("oudlow", "Oud low", "samples/Oud C4.wav", "oudBus", 0.62, pan=-0.12, params=dict(pluck, root=48))
sampler("ney", "Ney", "samples/Ney C5.wav", "neyBus", 0.8, params=dict(oneShot="Off", loop="Forward", loopStart=0.45, loopFade=0.6, attack=12, release=190, mono="On", glide=70))
synth("pad", "Tomb pad", "padBus", 0.8, dict(osc1Wave="Saw", osc2Wave="Triangle", osc2Octave=-1, oscMix=0.45, osc2Detune=-6, unison=5, spread=20, cutoff=900, resonance=0.12, attack=650, decay=2500, sustain=0.85,
                                             release=1500, lfoRate=0.13, lfoCutoff=0.5, noise=0.02, gain=3))
sampler("choir", "Choir", "factory:Melodic/Choir Air C5.wav", "padBus", 0.62, pan=0.1, params=dict(oneShot="Off", loop="Forward", loopStart=0.4, loopFade=0.8, attack=180, release=900))
synth("strings", "Strings", "stringBus", 0.75, dict(osc1Wave="Saw", osc2Wave="Saw", osc2Detune=-9, unison=5, spread=17, cutoff=2300, resonance=0.06, attack=120, decay=900, sustain=0.9, release=420, lfoRate=5.1, lfoPitch=5, gain=4))
synth("spicc", "Short strings", "stringBus", 0.7, dict(osc1Wave="Saw", osc2Wave="Saw", osc2Detune=8, unison=3, spread=13, cutoff=1500, envAmount=1.8, filterDecay=130, filterSustain=0.1, attack=4, decay=190, sustain=0.12,
                                                      release=110, noise=0.03, gain=8), pan=-0.1)
synth("brass", "War horns", "brassBus", 0.8, dict(osc1Wave="Saw", osc2Wave="Saw", osc2Octave=-1, osc2Detune=6, oscMix=0.5, unison=3, spread=12, cutoff=560, resonance=0.12, envAmount=2.2, filterAttack=70, filterDecay=700,
                                                 filterSustain=0.35, attack=28, decay=900, sustain=0.75, release=260, drive=0.15, gain=9))
synth("vox", "Vocal guide", "voxBus", 0.8, dict(osc1Wave="Triangle", osc2Wave="Pulse 25%", oscMix=0.25, cutoff=1900, attack=8, decay=400, sustain=0.8, release=70, lfoRate=5.4, lfoPitch=6))

# ---- Drums -------------------------------------------------------------------------------------

SNARE8 = "........x.......|" * 7
pattern("beatHook", "Beat chorus", 8,
        hits("kick", "X.....x...x.....|x..x......x..x..|X.....x...x...x.|x..x..x...x.x...|X.....x...x.....|x..x......x.....|X.....x...x..x..|x...x.......x.x.", velocity=0.82),
        hits("snare", SNARE8 + "........x...x.22", velocity=0.85), hits("clap", SNARE8 + "........x.......", velocity=0.8, at=0.06),
        hits("rimshot", "......o........o|..............o.|......o.........|...o...........o|......o........o|..............o.|......o...o.....|", velocity=0.8))
pattern("beatHook2", "Beat final", 8,
        hits("kick", "X.....x...x..x..|x..x..x...x..x..|X.....x...x...x.|x..x..x...x.x.x.|X..x..x...x.....|x..x......x..x..|X.....x...x..x..|x...x...........", velocity=0.82),
        hits("snare", "........x......o|........x..o....|........x......o|........x.....o.|........x......o|........x..o....|........x...x...|....x...x.x.2233", velocity=0.85),
        hits("clap", SNARE8 + "........x.......", velocity=0.85, at=0.06), hits("rimshot", "..o...o....o...o|" * 7, velocity=0.6))
pattern("beatV1", "Beat verse 1", 8,
        hits("kick", "X.........x.....|......x..x......|X.........x..x..|....x.....x.....|X.........x.....|x..x......x.....|X.....x...x.....|x......x........", velocity=0.8),
        hits("snare", SNARE8 + "........x.......", velocity=0.74), hits("rimshot", "...o........o...|......o........o|" * 4, velocity=0.75))
pattern("beatV2", "Beat verse 2", 8,
        hits("kick", "X..x......x.....|x..x...x..x.....|X..x......x..x..|x.....x...x.x...|X..x......x.....|x..x...x..x...x.|X..x......x..x..|x..............." , velocity=0.8),
        hits("clap", SNARE8 + "........x.......", velocity=0.78), hits("snare", "........o......o|........o..o....|" * 3 + "........o......o|........o.x.x.xx", velocity=0.7))
pattern("breakdown", "Drum break", 1, hits("kick", "x..x............", velocity=0.85), hits("clap", "........x.......", velocity=0.8), hits("rimshot", "..........o.x.xo", velocity=0.9))
pattern("build", "Snare build", 4, hits("snare", "x.......x.......|x...x...x...x...|x.x.x.x.x.x.x.x.|2222333344......", velocity=0.42),
        hits("snare", "................|................|........o.o.o.o.|xxxxxxxxXX......", velocity=0.5))

pattern("hatsHook", "Hats chorus", 8,
        hits("hat", """x.o.x.o.x.o.x3o.|x.oxx.o.x.o.x.22|x.o.x.o.x.4.x.o.|x.oxx.2.x.o.x.o.
                       x.o.x.o.x.o.x.3.|x.oxx.o.x.2.x.o.|x.o.x.ooxxo.x.o.|x.o.2.o.x.o.....""", velocity=0.66, humanize=0.18),
        part("hat", "C5:0.5 D5 Eb5 F#5 G5 A5 Bb5 C6", at=124, velocity=0.55),  # a roll that climbs
        hits("openhat", "................|......x.........|................|..............x.|................|......x.........|................|..............x.", velocity=0.7, length=1.6))
pattern("hatsV1", "Hats verse 1", 8,
        hits("hat", """x.o.x.o.x.o.x.o.|x.o.x.o.x.o.x.3.|x.o.x.o.x.oox.o.|x.o.2.o.x.o.x.o.
                       x.o.x.o.x.o.x.o.|x.o.xoo.x.o.x.4.|x.o.x.o.x.o.x.o.|x.o.x.o.2.2.....""", velocity=0.56, humanize=0.2),
        hits("openhat", "................|................|................|..............x.|................|................|..............x.|................", velocity=0.55, length=1.4))
pattern("hatsV2", "Hats verse 2", 8,  # leans on groups of three
        hits("hat", """x..x..x.x..x..x.|x..x..x.x..x..22|x..x..x.x..x..x.|x..x..x.3..x..x.
                       x..x..x.x..x..x.|x..x..2.x..x..x.|x..x..x.x..x..x.|x..x..x.2233....""", velocity=0.58, humanize=0.2),
        hits("hat", ".o..o....o..o...|" * 8, velocity=0.45), hits("openhat", "................|............x...|" * 4, velocity=0.5, length=1.5))

# Darbuka: maqsum under the choruses, saidi in the second verse, malfuf in the first
pattern("maqsum", "Darbuka maqsum", 4,
        hits("doum", "x.......x.......|x.......x.......|x.......x.......|x.......x..x....", velocity=0.72, humanize=0.15),
        hits("tek", "..x...x.....x...|..x...x.....x.x.|..x...x.....x...|..x...x...x.x.2.", velocity=0.72, humanize=0.2),
        hits("ka", "....o..o..oo..oo|...oo..o..oo.o.o|....o..o..oo..oo|...oo..oo..o.o.o", velocity=0.9, humanize=0.3),
        hits("riq", "x.o.x.o.x.o.x.o.|" * 4, velocity=0.6, humanize=0.25), hits("zill", "....x.......x...|" * 3 + "....x.......x.x.", velocity=0.7, humanize=0.2))
pattern("saidi", "Darbuka saidi", 4,
        hits("doum", "x.....x.x.......|x.....x.x.......|x.....x.x.......|x..x..x.x.....x.", velocity=0.76, humanize=0.15),
        hits("tek", "..x.........x...|..x.........x.2.|..x...o.....x...|..x.......x.x.xx", velocity=0.76, humanize=0.2),
        hits("ka", "....oo....oo..oo|....oo.o..o..o.o|....oo....oo..oo|....oo...oo..o..", velocity=0.9, humanize=0.3), hits("zill", "..x...x...x...x.|" * 4, velocity=0.5, humanize=0.25))
pattern("malfuf", "Darbuka malfuf", 4,
        hits("doum", "x...............|x.......x.......|x...............|x.......x.....x.", velocity=0.62, humanize=0.15),
        hits("tek", "...x..x....x..x.|...x..x....x..x.|...x..x....x..x.|...x..x....x.2..", velocity=0.52, humanize=0.25),
        hits("ka", ".o..o..oo.o..o..|.o..o..o.o..o..o|.o..o..oo.o..o..|.o..o..o.oo.....", velocity=0.7, humanize=0.3))
pattern("solo", "Darbuka solo", 4,
        hits("doum", "x.....x...x.....|x.....x...x...x.|x..x..x...x.....|x.....x.x.......", velocity=0.76, humanize=0.2),
        hits("tek", "..x.x...x...x.2.|..x.x..xx..x..x.|.x..x...x.x.x.2.|..x.2...x.x.2233", velocity=0.76, humanize=0.2),
        hits("ka", ".o.o.oo..o.o...o|.o.o.o...oo..o.o|..o..o.o.o.o.o.o|.o.o...o.o.o....", velocity=0.95, humanize=0.3), hits("riq", "x...x...x...x...|" * 4, velocity=0.7))

# ---- 808: follows the kick, slides where ~ is ----------------------------------------------------

pattern("subHook", "808 chorus", 8, part("sub", """
    D2:6 D2:4 A2:3~ D3 | Eb2:3 Eb2:7 Eb2:3 Bb2 | C3:6 C3:4 G2 G2:2~ | D2:3 D2 D2:4 D2:2 F#2~ D3 |
    G2:6 G2:4 D3:3~ G2 | Eb2:3 Eb2:7 Eb2:6 | C3:6 C3:4 G2:3 C3 | D2:4 D2:8 D3:2~ A2~""", velocity=0.85))
pattern("subHook2", "808 final", 8, part("sub", """
    D2:6 D2:4 A2:3~ D3 | Eb2:3 Eb2 Eb2:4 G2:3~ Eb3 | C3:6 C3:4 G2 C3:2~ | D3:3~ D2 D2:4 D2:2 A2~ D3 |
    G2:3 G2 G2:4 D3:3~ G2 | Eb2:3 Eb2:7 Bb2:3~ Eb3 | C3:6 C3:4 Eb3:3~ C3 | D2:4 D2:12""", velocity=0.85))
pattern("subV1", "808 verse 1", 8, part("sub", """
    D2:10 D2:6 | r:6 D2:3 D2:5 C3:2~ | Eb2:10 Eb2:3 G2 | r:4 D2:6 D2:4 A2:2~ |
    D2:10 D2:6 | C3:3 C3:7 C3:4 D3:2~ | Eb2:6 Eb2:4 Eb2:6 | D2:7 D3:5~ D2:4""", velocity=0.8))
pattern("subV2", "808 verse 2", 8, part("sub", """
    D2:3 D2:7 D2:4 D3:2~ | C3:3 C3:4 C3:3 G2:6 | Eb2:3 Eb2:7 Eb2:3 Bb2~ | D2:6 D2:4 D2:2 A2 D3~ |
    D2:3 D2:7 D2:6 | G2:3 G2:4 G2 D3:3~ G2:2~ | Eb2:3 Eb2:7 Eb2:3 F#2~ | D2:12 r:4""", velocity=0.82))
pattern("subBridge", "808 bridge", 4, part("sub", "G2:16 | Eb2:16 | C3:16 | D2:10 D3:6~", velocity=0.55))

# ---- Oud: the hook, its variations and the riffs of the verses ------------------------------------

HOOK = """A5:3 Bb5:1 A5:2 G5 F#5:3 G5:1 F#5:2 Eb5 | G5:3 F#5:1 Eb5:2 F#5 G5:6 r:2 | G5:3 A5:1 G5:2 F#5 Eb5:3 F#5:1 Eb5:2 C5 | D5:3 Eb5:1 F#5:2 Eb5 D5:8 |
          Bb5:3 C6:1 Bb5:2 A5 G5:3 A5:1 Bb5:2 A5 | G5:3 Bb5:1 A5:2 G5 F#5:4 G5 | C6:3 Bb5:1 A5:2 G5 F#5:3 G5:1 F#5:2 Eb5 |"""
HOOK_END = " D5:2 D5:1 Eb5 F#5:2 A5 D6:8"
# The same tune with the hand of a player: grace notes, tremolo on the long notes, and an ending that falls
ORNATE = """A5:3 Bb5:1 A5:1 Bb5:0.5 A5 G5:2 F#5:3 G5:1 F#5:2 Eb5 | G5:3 F#5:1 Eb5:2 F#5 G5:1 G5@0.55 G5@0.6 G5@0.65 G5:0.5@0.5 G5@0.55 G5@0.6 G5@0.65 r:2 |
            G5:3 A5:1 G5:1 A5:0.5 G5 F#5:2 Eb5:3 F#5:1 Eb5:2 C5 | D5:3 Eb5:1 F#5:1 G5 F#5 Eb5 D5:4 A4:2 D5 |
            Bb5:3 C6:1 D6:2 Bb5 A5:3 Bb5:1 G5:2 A5 | G5:3 Bb5:1 A5:1 Bb5:0.5 A5 G5:2 F#5:1 G5 A5 F#5 G5:4 | C6:3 D6:1 C6:2 Bb5 A5:3 G5:1 F#5:2 Eb5 |
            A5:1 Bb5:0.5 A5 G5:1 F#5 Eb5:2 F#5 D5:8"""
pattern("hook", "Oud hook", 8, part("oud", HOOK + HOOK_END, velocity=0.8, humanize=0.2),
        part("oudlow", "D4:6 r:4 A4:6 | Eb4:6 r:4 Bb4:6 | C4:6 r:4 G4:6 | D4:6 r:4 A4:6 | G4:6 r:4 D4:6 | Eb4:6 r:4 Bb4:6 | C4:6 r:4 G4:6 | D4:4 A4:2 F#4 D4:8", velocity=0.6, humanize=0.2))
pattern("hookOrnate", "Oud hook, ornate", 8, part("oud", ORNATE, velocity=0.8, humanize=0.2), part("oudlow", HOOK + HOOK_END, transpose=-12, velocity=0.55, humanize=0.2))
pattern("riffV1", "Oud verse 1", 8, part("oudlow", """
    D5:2 r:1 D5 Eb5:2 D5 r:8 | r:4 A4:2 Bb4 A4:4 r | Eb5:2 r:1 Eb5 F#5:2 Eb5 r:8 | r:4 C5:2 Bb4:1 C5 D5:6 r:2 |
    D5:2 r:1 D5 Eb5:2 F#5 r:8 | r:4 G5:2 Eb5 C5:4 r | Bb4:2 r:1 Bb4 Eb5:2 G5 r:8 | F#5:1 G5 F#5 Eb5 D5:4 r:8""", velocity=0.78, humanize=0.2))
pattern("riffV1b", "Oud verse 1, higher", 8, part("oudlow", """
    D5:2 r:1 D5 A5:2 G5 r:8 | r:4 F#5:2 Eb5 D5:4 r | G5:2 r:1 F#5 Eb5:2 Bb4 r:8 | r:4 C5:1 D5 Eb5 C5 D5:6 r:2 |
    A5:2 r:1 A5 Bb5:2 A5 r:8 | r:4 G5:2 Eb5 C5:4 r | Eb5:1 F#5 G5 Bb5 A5:2 G5 r:8 | F#5:2 Eb5 D5:4 r:8""", velocity=0.74, humanize=0.2))
pattern("riffV2", "Oud verse 2", 8, part("oudlow", """
    D4:3 D4 D5:2 r:8 | C4:3 C4 C5:2 r:4 Eb5:1 C5 Bb4 G4 | Eb4:3 Eb4 Eb5:2 r:8 | D4:3 A4 D5:2 r:4 F#5:1 Eb5 D5 C5 |
    D4:3 D4 D5:2 r:8 | G4:3 G4 Bb4:2 r:4 D5:1 C5 Bb4 A4 | Eb4:3 Bb4 Eb5:2 r:4 G5:1 F#5 Eb5:2 | D5:1 Eb5 F#5 G5 A5 Bb5 A5 G5 F#5:4 r""", velocity=0.8, humanize=0.2))
pattern("tremolo", "Oud tremolo", 4, part("oud", "G5:0.5@0.35 " + "G5@0.3 G5@0.36 " * 15 + "G5@0.3 | " + "Eb5@0.36 Eb5@0.3 " * 16 + "| " + "Eb5@0.4 Eb5@0.32 " * 8 + "C5@0.42 C5@0.34 " * 8
                                              + "| " + "D5@0.46 D5@0.38 " * 8 + "D5:8@0.7", humanize=0.1))
pattern("hookSlow", "Oud farewell", 8, part("oud", """A5:6 Bb5:2 A5:4 G5 | F#5:6 G5:2 F#5:4 Eb5 | G5:6 F#5:2 Eb5:4 F#5 | D5:16 | r:16 | r:8 A5:2 G5 F#5 Eb5 | D5:16 | r:16""", velocity=0.66, humanize=0.25),
        part("oudlow", "D4+A4:16 | D4+A4:16 | C4+G4:16 | D4+A4:16 | D4:16 | Eb4:8 r | D4+A4+D5:16 | r:16", velocity=0.55, humanize=0.25))

# ---- Ney ---------------------------------------------------------------------------------------

pattern("neyIntro", "Ney opening", 8, part("ney", """
    r:4 A5:6~ Bb5:1~ A5~ G5:4 | F#5:10~ Eb5:1~ F#5 r:4 | r:4 G5:5~ A5:1~ Bb5:2~ A5:4 | A5:2~ G5~ F#5:8 r:4 |
    r:2 D6:6~ C6:1~ Bb5~ C6:2~ A5:4 | Bb5:3~ A5:1~ G5:3~ F#5:1~ G5:8 | Eb5:4~ F#5~ G5:2~ F#5~ Eb5:4 | D5:14 r:2""", velocity=0.75))
pattern("neyCounter", "Ney counter-melody", 8, part("ney", """
    r:8 D6:8 | Eb6:6~ D6:2~ Bb5:6 r:2 | r:8 C6:8 | A5:4~ Bb5:1~ A5:3~ F#5:6 r:2 | r:8 D6:8 | Eb6:4~ G6:4~ F#6:2~ Eb6:4 r:2 | Eb6:6~ D6:2~ C6:8 | D6:14 r:2""", velocity=0.62))
pattern("neyAnswers", "Ney answers", 8, part("ney", """
    r:16 | r:10 A5:2~ Bb5:1~ A5~ F#5:2 | G5:6 r:10 | r:16 | r:16 | r:10 C6:2~ Bb5:1~ A5~ G5:2 | G5:6 r:10 | r:8 D6:1~ C6~ Bb5~ A5~ F#5:4""", velocity=0.55))
pattern("neySolo", "Ney solo", 8, part("ney", """
    r:2 G5:2~ Bb5~ D6:7~ Eb6:1~ D6:2 | Bb5:6~ C6:1~ Bb5~ G5:6 r:2 | r:2 Eb6:5~ D6:1~ C6:2~ D6:1~ C6~ Bb5:4 | A5:3~ Bb5:1~ A5:2~ G5~ F#5:6 r:2 |
    G6:6~ F#6:1~ Eb6~ D6:4~ Bb5 | Eb6:3~ F#6:1~ G6:6~ F#6:2~ Eb6:4 | C6:2~ D6~ Eb6:4~ D6:2~ C6~ A5:4 | D6:10 r:6""", velocity=0.72))
pattern("neyEnd", "Ney farewell", 8, part("ney", "r:16 | r:16 | r:16 | r:4 A5:6~ Bb5:1~ A5~ G5:4 | F#5:6~ G5:2~ F#5:4~ Eb5 | Eb5:6~ F#5:2~ Eb5:8 | D5:16~ | D5:12 r:4", velocity=0.66))

# ---- Harmony -----------------------------------------------------------------------------------

LOW = {"D": "D4+A4+D5+F#5", "Eb": "Eb4+Bb4+Eb5+G5", "Cm": "C4+G4+C5+Eb5", "Gm": "G4+Bb4+D5+G5", "D5": "D4+A4+D5"}


def chords(names, length=16):
    return " | ".join(f"{LOW[n]}:{length}" for n in names.split())


CHORUS, VERSE1, VERSE2, BRIDGE = "D Eb Cm D Gm Eb Cm D", "D5 D5 Eb D5 D5 Cm Eb D", "D5 Cm Eb D5 D5 Gm Eb D", "Gm Eb Cm D Gm Eb Cm D"
pattern("padIntro", "Pad opening", 8, part("pad", chords("D5 D5 Eb D5 D5 Cm Eb D"), velocity=0.6))
pattern("padOutro", "Pad farewell", 8, part("pad", chords("D5 D Cm D D5 Eb D5 D5"), velocity=0.55))
pattern("padHook", "Pad chorus", 8, part("pad", chords(CHORUS), velocity=0.6))
pattern("padV1", "Pad verse 1", 8, part("pad", chords(VERSE1), velocity=0.5))
pattern("padV2", "Pad verse 2", 8, part("pad", chords(VERSE2), velocity=0.5))
pattern("padBridge", "Pad bridge", 8, part("pad", chords(BRIDGE), velocity=0.62), part("choir", chords(BRIDGE), velocity=0.6))
pattern("choirHook", "Choir chorus", 8, part("choir", "A5+D5:16 | Bb5+Eb5:16 | G5+Eb5:16 | F#5+D5:16 | Bb5+D5:16 | Bb5+G5:16 | C6+Eb5:16 | D6+F#5:16", velocity=0.62))

ROOTS = {"D": ("D4", "A4", "D5", "F#4"), "Eb": ("Eb4", "Bb4", "Eb5", "G4"), "Cm": ("C4", "G4", "C5", "Eb4"), "Gm": ("G4", "D5", "G5", "Bb4")}


def gallop(names, shapes):
    """Short strings that ride over the drums; the figure changes from bar to bar."""
    bars = []
    for i, name in enumerate(names.split()):
        low, fifth, top, third = ROOTS[name]
        bars.append(shapes[i % len(shapes)].format(l=low, f=fifth, t=top, h=third))
    return " | ".join(bars)


GALLOP = ("{l}:2! {l}:1 {l} {f}:2 {t} {l}! {l}:1 {f} {t}:2 {f}", "{l}:2! {l}:1 {l} {h}:2 {f} {l}! {h}:1 {f} {t}:1 {f} {h} {f}",
          "{l}:2! {l}:1 {l} {f}:2 {t} {l}! {l}:1 {f} {h}:2 {l}", "{l}:2! {l}:1 {h} {f}:2 {h} {t}! {f}:1 {h} {l}:4")
pattern("spiccHook", "Short strings chorus", 8, part("spicc", gallop(CHORUS, GALLOP), velocity=0.62, humanize=0.15))
pattern("spiccV", "Short strings verse", 8, part("spicc", """
    D4:2 r:4 D4:2 r:2 A4 D4 r | D4:2 r:4 D4:2 r:2 Bb4 A4 r | Eb4:2 r:4 Eb4:2 r:2 Bb4 Eb4 r | D4:2 r:4 D4:2 r:2 F#4 Eb4 D4 |
    D4:2 r:4 D4:2 r:2 A4 D4 r | C4:2 r:4 C4:2 r:2 G4 C4 r | Eb4:2 r:4 Eb4:2 r:2 G4 Bb4 r | D4:1 D4 D4:2 Eb4 F#4 D4:4 r""", velocity=0.55, humanize=0.2))
pattern("stringLine", "String line", 8, part("strings", """
    D5+A5:16 | Eb5+G5:10 F#5:2 G5:4 | Eb5+C6:16 | D5+A5:10 G5:2 F#5:4 | D5+Bb5:16 | G5+Bb5:10 A5:2 G5:4 | Eb5+C6:10 Bb5:2 A5:4 | F#5+D6:16""", velocity=0.6))
pattern("stringHigh", "String melody, high", 8, part("strings", """
    A6:6 G6:2 F#6:6 Eb6:2 | G6:12 F#6:2 Eb6 | G6:6 A6:2 G6:4 Eb6 | D6:12 Eb6:2 F#6 | Bb6:6 A6:2 G6:4 Bb6 | A6:4 G6 F#6 G6 | C7:6 Bb6:2 A6:4 F#6 | D6:2 F#6 A6:4 D7:8""", velocity=0.5),
        part("strings", chords(CHORUS), velocity=0.36))
pattern("stringSwell", "String swell", 8, part("strings", "D4+A4:16 | D4+A4:16 | Eb4+Bb4:16 | D4+A4:16 | D4+A4+D5:16 | C4+G4+Eb5:16 | Eb4+Bb4+G5:16 | D4+A4+F#5:12 r:4", velocity=0.5))
pattern("horns", "War horns", 8, part("brass", """
    D3+D4:3 r:3 D3+D4:2 r:2 A3+A4:3 D4:3 | Eb3+Eb4:6 r:4 Bb3+Bb4:6 | C3+C4:3 r:3 C3+C4:2 r:2 G3+G4:3 C4:3 | D3+D4:10 r:6 |
    G3+G4:3 r:3 G3+G4:2 r:2 D4:3 G4 | Eb3+Eb4:6 r:4 Bb3+Bb4:6 | C3+C4:6 Eb4:4 G4:6 | A3+A4:4 F#4 D3+D4:8""", velocity=0.7))
pattern("hornCall", "Horn call", 4, part("brass", "D4:6 A4:2 A4:8 | G4:4 A4:2 Bb4 G4:8 | D4:6 A4:2 Bb4:8 | A4:3 G4:1 F#4:2 Eb4 D4:8", velocity=0.55))

# ---- Vocal guide -------------------------------------------------------------------------------

lyrics.check()
for number, (name, first, length, lines) in enumerate(lyrics.SECTIONS):
    pattern(f"vox{number}", f"Vocal {name.lower()}", length, *(part("vox", notes, at=(bar - first) * 16, velocity=0.75) for bar, _, notes in lines))

# ---- Arrangement -------------------------------------------------------------------------------

do("pattern.remove", pattern="$pattern")  # the empty one that every project starts with
for name, first, _, _ in lyrics.SECTIONS:
    do("marker.add", bar=first, name=name)
rows = {
    "Beat": dict(beatHook="9-16 17-23 41-47", breakdown="24 48", beatV1="25-31 33-39", beatV2="49-56 57-64", build="69-72", beatHook2="73-80 81-88"),
    "Hats": dict(hatsHook="9-16 17-23 41-47 73-80 81-88", hatsV1="27-32 33-39", hatsV2="49-56 57-63"),
    "808": dict(subHook="9-16 17-23 41-47 73-80", subV1="25-31 33-39", subV2="49-56 57-64", subBridge="65-68", subHook2="81-88"),
    "Darbuka": dict(malfuf="5-8 33-40", maqsum="17-23 41-47 73-80", saidi="49-52 53-56 57-60", solo="61-64 81-84 85-88", ),
    "Darbuka 2": dict(malfuf="89-94"),
    "Oud": dict(hook="9-16 41-47 73-80", hookOrnate="17-23 81-88", riffV1="25-32", riffV1b="33-40", riffV2="49-56 57-64", tremolo="69-72", hookSlow="89-96"),
    "Ney": dict(neyIntro="1-8", neyAnswers="33-40 57-64", neyCounter="17-23 41-47 81-88", neySolo="65-72", neyEnd="89-96"),
    "Pads": dict(padIntro="1-8", padOutro="89-96", padHook="9-16 17-24 41-48 73-80 81-88", padV1="25-32 33-40", padV2="49-56 57-64", padBridge="65-72"),
    "Choir": dict(choirHook="17-24 73-80 81-88"),
    "Short strings": dict(spiccHook="9-16 17-23 41-47 73-80 81-88", spiccV="33-40 57-64"),
    "Strings": dict(stringSwell="1-8 25-32", stringLine="17-24 41-48 73-80", stringHigh="81-88"),
    "Horns": dict(hornCall="21-23 61-64", horns="73-80 81-88"),
    "Vocal guide": {f"vox{n}": f"{first}-{first + length - 1}" for n, (_, first, length, _) in enumerate(lyrics.SECTIONS)},
}
table = []
for n, (name, row) in enumerate(rows.items(), 1):
    do("track.set", track=f"$track{n}", name=name) if n <= 12 else do("track.add", f"track{n}", name=name)
    table += [{"source": f"${source}", "track": f"$track{n}", "bars": bars} for source, bars in row.items() if bars]
do("clips.place", rows=table)

# Transitions are audio clips; those that lead somewhere end exactly on the bar line
do("track.add", "fxTrack", name="Transitions")
do("track.add", "fxTrack2", name="Hits")
do("track.add", "airTrack", name="Desert")
for track in ("fxTrack", "fxTrack2", "airTrack"):
    do("track.set", track=f"${track}", mixerTrack="$fxBus")
for alias, path in dict(riser="factory:Effects/Riser.wav", fall="factory:Effects/Fall.wav", impact="factory:Effects/Impact.wav", whoosh="factory:Effects/Whoosh.wav", crash="factory:Drums/Crash.wav",
                        wind="samples/Desert Wind.wav").items():
    do("sample.add", alias, path=path)
ticks = lambda seconds: round(seconds * BPM / 60 * 960)
at = lambda bar: round((bar - 1) * BAR)


def audio(source, track, start, seconds, gain, **more):
    return dict(kind="audio", source=f"${source}", track=f"${track}", start=start, length=ticks(seconds), gain=gain, **more)


clips = [audio("riser", "fxTrack", at(bar) - ticks(4.0), 4.0, gain) for bar, gain in ((9, 0.55), (41, 0.4), (73, 0.7))]
clips += [audio("crash", "fxTrack", at(bar) - ticks(2.55), 2.55, 0.5, reverse=True) for bar in (17, 25, 49, 65, 89)]
clips += [audio("impact", "fxTrack2", at(bar), 3.0, gain) for bar, gain in ((9, 0.6), (41, 0.55), (65, 0.75), (73, 0.75), (89, 0.6))]
clips += [audio("crash", "airTrack", at(bar), 2.55, gain) for bar, gain in ((9, 0.42), (17, 0.34), (41, 0.42), (49, 0.3), (73, 0.5), (81, 0.4))]
clips += [audio("fall", "fxTrack2", at(bar), 3.0, 0.4, fadeOut=ticks(1)) for bar in (25, 49)]
clips += [audio("whoosh", "fxTrack2", at(bar) - ticks(0.75), 1.1, 0.45) for bar in (33, 57, 81)]
clips += [audio("wind", "airTrack", at(bar), 8.9, gain, fadeIn=ticks(1.5), fadeOut=ticks(2)) for bar, gain in ((1, 0.8), (65, 0.6), (89, 0.6))]
clips += [audio("wind", "fxTrack", at(5), 6.0, 0.55, audioOffset=2.0, fadeIn=ticks(2), fadeOut=ticks(2)), audio("wind", "fxTrack2", at(93.5), 7.0, 0.6, audioOffset=1.5, fadeIn=ticks(2), fadeOut=ticks(3))]
do("clips.add", clips=clips)

# Movement: the pad opens before each chorus, the beat is heard through a wall, the ending fades into the desert
do("track.add", "auto1", name="Pad filter")
do("track.add", "auto2", name="Levels")
do("effect.add", "wall", track="$snareBus", type="filter", params=dict(mode="Low-pass", cutoff=20000, resonance=0.1))
do("automation.write", target="$pad.device", param="cutoff", track="$auto1",
   curve="1:260 8.5:1500^0.4 9:1300 24:1700 25:480 39:700 41:1700^0.5 48:1400 49:480 63:900 65:500 72.5:2600^0.5 73:1700 88:2100 89:900 96:240")
do("automation.write", target="$wall", param="cutoff", track="$auto2", curve="68.9:20000 69:500 72.5:15000^0.3 73:20000")
do("automation.write", target="$master", param="volume", track="$auto2", curve="93:1 97:0.45^0.5")
do("mixer.set", track="$voxBus", mute=True)


def cli(*args, stdin=None):
    result = subprocess.run([str(CLI), *map(str, args)], cwd=HERE, input=stdin, capture_output=True, encoding="utf-8")
    if result.returncode:
        sys.exit(f"{' '.join(map(str, args))}\n{result.stdout}{result.stderr}")
    return result.stdout


if __name__ == "__main__":
    (HERE / "script.json").write_text("[\n" + ",\n".join(json.dumps(entry) for entry in script) + "\n]\n", encoding="utf-8", newline="\n")
    if not (HERE / "samples").exists() or "--sounds" in sys.argv:
        sounds.write(HERE / "samples")
    lrc, page = lyrics.sheets(BPM)
    (HERE / "lyrics.lrc").write_text(lrc, encoding="utf-8", newline="\n")
    (HERE / "lyrics.md").write_text(page, encoding="utf-8", newline="\n")
    project = HERE / f"{TITLE}.sonarium"
    print(cli("run", "script.json", "--save", project, "--midi", HERE / f"{TITLE}.mid"))
    if "--audio" in sys.argv:
        out = HERE / "export"
        guide = '[["mixer.set", {"track": "$mixer:Vocal guide", "mute": false}]]'  # not saved: only this rendering hears the guide
        with ThreadPoolExecutor() as pool:
            jobs = [pool.submit(cli, "render", project, out / f"{TITLE} (instrumental).wav"),
                    pool.submit(cli, "run", "-", "--project", project, "--render", out / f"{TITLE} (vocal guide).wav", "--stems", out / "stems" / f"{TITLE}.wav", stdin=guide)]
            print("".join(job.result() for job in jobs))
