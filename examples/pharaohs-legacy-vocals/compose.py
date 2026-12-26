"""Adds rap and singing to "Pharaoh's Legacy" with SonariumCli. The original example is only read.

    python compose.py             writes script.json, renders the voices and saves the project
    python compose.py --audio     also renders the song, the voices alone, and the music alone (export/)

Needs the vocal engines: scripts/install_vocals.ps1. Rendering takes a while; finished phrases are kept, so it can be interrupted.
Further words go to "vocals render", for example --backend cpu or --quality high.
"""
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
ORIGINAL = HERE.parent / "pharaohs-legacy"
sys.path.insert(0, str(ORIGINAL))
sys.dont_write_bytecode = True  # nothing is written into the folder of the original

import lyrics  # noqa: E402  (of the original)
import verses  # noqa: E402

CLI = Path(os.environ.get("SONARIUM_CLI", HERE.parents[1] / "build/release/SonariumCli_artefacts/Release/SonariumCli.exe"))
TITLE = "Pharaoh's Legacy (vocals)"
script = []


def do(command, alias=None, **args):
    script.append([command, args, alias] if alias else [command, args])


# ---- Words ---------------------------------------------------------------------------------------

section = {name: [dict(bar=bar, text=text, notes=notes) for bar, text, notes in lines] for name, _, _, lines in lyrics.SECTIONS}
rapped = [dict(p, expression=0.75) for p in section["Intro"] + verses.phrases(verses.VERSE_1) + verses.phrases(verses.VERSE_2)]
chorus = section["Chorus"] + section["Chorus 2"] + section["Final chorus"]
sung = chorus + section["Bridge"] + section["Outro"]
punched = [p for p in rapped if p["bar"] in (35, 38, 61, 63)]  # said twice, for weight

# ---- Mixer ---------------------------------------------------------------------------------------


def bus(alias, name, volume, *effects, **more):
    do("mixer.add", alias, name=name, volume=volume, effects=[{"type": kind, "params": params} for kind, params in effects], **more)


bus("vocals", "Vocals", 1.0, ("compressor", dict(threshold=-14, ratio=2, attack=8, release=90, makeup=1)))
bus("room", "Vocal room", 0.5, ("reverb", dict(size=0.42, damping=0.5, preDelay=18, lowCut=300, mix=1)), ("eq", dict(lowCut=300, highCut=8000)), output="$vocals")
bus("echo", "Vocal echo", 0.5, ("delay", dict(division="1/4", feedback=0.3, mix=1, highCut=3500)), ("eq", dict(lowCut=350)), output="$vocals")
bus("rapBus", "Rap", 1.0, ("eq", dict(lowCut=95, midFreq=320, midGain=-2.5, highMidFreq=3600, highMidGain=3, highFreq=8500, highGain=3)),
    ("compressor", dict(threshold=-24, ratio=4, attack=4, release=60, makeup=5)), ("saturator", dict(drive=5, output=-2, mix=0.35)), output="$vocals")
bus("hookBus", "Hooks", 0.95, ("eq", dict(lowCut=110, midFreq=350, midGain=-2, highMidFreq=3200, highMidGain=2, highFreq=9000, highGain=3)),
    ("compressor", dict(threshold=-22, ratio=3, attack=8, release=110, makeup=4)), output="$vocals")
for side, pan in (("Left", -0.6), ("Right", 0.6)):
    bus(f"double{side}", f"Double {side.lower()}", 0.42, ("eq", dict(lowCut=180, highFreq=8000, highGain=2)), ("compressor", dict(threshold=-24, ratio=4, attack=5, release=90, makeup=4)), pan=pan, output="$vocals")
for source, room, echo in (("rapBus", 0.1, 0.03), ("hookBus", 0.34, 0.2), ("doubleLeft", 0.35, 0.0), ("doubleRight", 0.35, 0.0)):
    do("mixer.send", track=f"${source}", target="$room", amount=room)
    if echo:
        do("mixer.send", track=f"${source}", target="$echo", amount=echo)

# All instruments go through one track, which makes room for the voice
bus("music", "Music", 0.72, ("eq", dict(highMidFreq=2800, highMidGain=-2, highMidQ=0.7)), ("compressor", dict(threshold=-26, ratio=1.8, attack=12, release=160)))
do("device.set", device="$music.effect2", sidechain="$vocals")
for name in ("Hall", "Kick", "808", "Snare and clap", "Hats", "Darbuka", "Oud", "Ney flute", "Pads", "Strings", "Brass", "Transitions"):
    do("mixer.set", track=f"$mixer:{name}", output="$music")

# ---- Voices --------------------------------------------------------------------------------------


def voice(alias, name, delivery, output, phrases, seed):
    do("vocal.addTrack", alias, name=name, engine="soulx", voice="am_michael", delivery=delivery)
    do("track.set", track=f"${alias}.track", mixerTrack=f"${output}")
    do("vocal.write", vocal=f"${alias}", phrases=[dict(p, seed=SEEDS.get((name, p["bar"]), seed)) for p in phrases])


# Takes differ by their seed. These lines were clearer with another one (a pickup counts to the bar before)
SEEDS = {("Verses", bar): seed for bar, seed in {25: 3, 27: 4, 29: 5, 35: 5, 38: 2, 48: 2, 54: 5, 61: 5, 63: 2}.items()}
SEEDS |= {("Verse punches", bar): seed for bar, seed in {38: 1, 61: 4, 63: 1}.items()}
SEEDS |= {("Hooks", p["bar"]): 2 for p in chorus}
SEEDS |= {(name, bar): seed for name, seed in (("Hooks", 12), ("Hook double left", 13), ("Hook double right", 11)) for bar in (23, 47, 87)}
SEEDS |= {("Hook double right", bar): 4 for bar in (9, 17, 41, 73, 81)}

voice("rap", "Verses", "rap", "rapBus", rapped, 1)
voice("rapDouble", "Verse punches", "rap", "doubleLeft", punched, 2)
voice("hooks", "Hooks", "sung", "hookBus", sung, 1)
voice("left", "Hook double left", "sung", "doubleLeft", chorus, 1)
voice("right", "Hook double right", "sung", "doubleRight", chorus, 3)


def cli(*args, stdin=None):
    result = subprocess.run([str(CLI), *map(str, args)], cwd=HERE, input=stdin, capture_output=True, encoding="utf-8")
    if result.returncode:
        sys.exit(f"{' '.join(map(str, args))}\n{result.stdout}{result.stderr}")
    return result.stdout


def sheet():
    """The words, as they are heard in this version."""
    page = ["# Pharaoh's Legacy, vocal version", "", "Original lyrics. The verses are new and faster than in the first version; the rest is the same."]
    for name, first, length, lines in lyrics.SECTIONS:
        shown = {"Verse 1": verses.phrases(verses.VERSE_1), "Verse 2": verses.phrases(verses.VERSE_2)}.get(name) or [dict(text=text) for _, text, _ in lines]
        page += ["", f"## {name} (bars {first} to {first + length - 1})", ""] + [p["text"].replace("-", "") + "  " for p in shown]
    return "\n".join(page) + "\n"


if __name__ == "__main__":
    (HERE / "script.json").write_text("[\n" + ",\n".join(json.dumps(entry) for entry in script) + "\n]\n", encoding="utf-8", newline="\n")
    (HERE / "lyrics.md").write_text(sheet(), encoding="utf-8", newline="\n")
    project = HERE / f"{TITLE}.sonarium"
    print(cli("run", "script.json", "--project", ORIGINAL / "Pharaoh's Legacy.sonarium", "--save", project))
    print(cli("vocals", "render", project, "--save", project, *[a for a in sys.argv[1:] if a != "--audio"]).splitlines()[-2])
    if "--audio" in sys.argv:
        out = HERE / "export"
        alone = lambda other: json.dumps([["mixer.set", {"track": f"$mixer:{other}", "mute": True}]])  # not saved
        with ThreadPoolExecutor() as pool:
            jobs = [pool.submit(cli, "render", project, out / f"{TITLE}.wav"),
                    pool.submit(cli, "run", "-", "--project", project, "--render", out / f"{TITLE}, voices only.wav", stdin=alone("Music")),
                    pool.submit(cli, "run", "-", "--project", project, "--render", out / f"{TITLE}, music only.wav", stdin=alone("Vocals"))]
            print("".join(job.result() for job in jobs))
