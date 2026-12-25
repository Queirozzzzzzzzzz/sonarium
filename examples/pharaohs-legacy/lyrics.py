"""The words of "Pharaoh's Legacy" and how they sit on the beat.

Each line: first bar, text with "-" between syllables, and one note per syllable in Sonarium's notation. The guide track, the
time stamps and the lyric sheet all come from here, so they cannot disagree.
"""

# Flows for the verses: H is a stressed syllable, M one in between. Two bars each.
WALK = "H:2 M:1 M H:4 M:2 M H M | M:2 H:6 r:8"
LEAN = "H:3 M:1 M:2 H M r M H | M:2 M H:8 r:4"
STOP = "H:2 M:1 M H:2 M r M H M:1 M | H:8 r:8"
ROLL = "H:4/3 M M H M M H M M r:4 | H:6 r:10"

HOOK = {
    1: ("Pha-raoh's le-ga-cy, gold in my veins", "A4:3 Bb4:1 A4:2 G4 F#4:4 r | G4:3 F#4:1 Eb4:2 G4:8 r:2"),
    2: ("built out of sand but the pyr-a-mid re-mains.", "G4:3 A4:1 G4:2 F#4 Eb4 F#4 r:4 | D4:2 Eb4:1 F#4 Eb4:2 D4:8 r:2"),
    3: ("Ra on my shoul-ders, the sun ne-ver wanes,", "Bb4:3 C5:1 Bb4:2 A4 G4:4 r | F#4:1 G4:3 Bb4:2 A4 G4:6 r:2"),
    4: ("time took the kings but it don't take the name.", "C5:3 Bb4:1 A4:2 G4:4 F#4:1 G4 r:4 | A4:3 G4:1 F#4:2 D4:8 r:2"),
    5: ("Pha-raoh's le-ga-cy, carved in the stone,", "A4:3 Bb4:1 A4:2 G4 F#4:4 r | G4:3 A4:1 Bb4:2 G4:8 r:2"),
    6: ("e-ven the Nile knows the way to my throne.", "G4:3 A4:1 G4:2 F#4:4 Eb4:1 F#4 r:4 | G4:3 F#4:1 Eb4:2 D4:8 r:2"),
    7: ("Weigh up my heart, I was ne-ver a-lone,", "Bb4:3 C5:1 Bb4:2 A4:4 G4:1 A4 r:4 | Bb4:3 A4:1 F#4:2 G4:8 r:2"),
    8: ("dy-nas-ties fall, I'm e-ter-nal, I'm home.", "C5:3 Bb4:1 A4:2 G4:4 A4:1 Bb4 r:4 | C5:3 A4:1 F#4:2 D5:8 r:2"),
    9: ("dy-nas-ties fall, but I rise, bone by bone.", "C5:3 Bb4:1 A4:2 G4:4 A4:1 Bb4 r:4 | C5:3 A4:1 F#4:2 D5:8 r:2"),
}


def hook(bar, *numbers):
    return [(bar + 2 * i, *HOOK[n]) for i, n in enumerate(numbers)]


def rap(bar, *lines):
    """Verses move around a speaking pitch that lifts and falls from line to line."""
    pitches = (("F#4", "D4"), ("G4", "D4"), ("Eb4", "D4"), ("F#4", "D4"), ("G4", "Eb4"), ("A4", "F#4"), ("G4", "Eb4"), ("F#4", "D4"))
    return [(bar + 2 * i, text, flow.replace("H", pitches[i][0]).replace("M", pitches[i][1])) for i, (text, flow) in enumerate(lines)]


SECTIONS = [
    ("Intro", 1, 8, [(5, "Hear the sand.", "D4:3 D4:1 D4:8 r:4 | r:16"),
                     (7, "It re-mem-bers e-very name.", "D4:2 D4:1 Eb4:3 D4:6 r:4 | D4:2 D4 D4:8 r:4")]),
    ("Chorus", 9, 16, hook(9, 1, 2, 3, 4, 5, 6, 7, 8)),
    ("Verse 1", 25, 16, rap(25,
        ("Born by the Nile when the wa-ter ran red,", WALK),
        ("crown on the cra-dle and weight on my head.", LEAN),
        ("De-sert wind whis-per what the proph-ets had said:", "H:4/3 M M H M M M H:8/3 M:4/3 r:8/3 | M:2 H:6 r:8"),
        ("you can bu-ry the bo-dy, the king is-n't dead.", "M:1 M H:2 M M H M r M | H:2 M:1 M H:6 r"),
        ("Char-iot wheels cut a road through the heat,", "H:2 M:1 H:3 M:1 M H:4 M:2 M | H:8 r"),
        ("ten thou-sand san-dals all march to my beat.", WALK),
        ("Scribes in the tem-ple write down e-very feat,", LEAN),
        ("gods in the col-umns get up from their seat.", STOP))),
    ("Chorus 2", 41, 8, hook(41, 1, 2, 7, 8)),
    ("Verse 2", 49, 16, rap(49,
        ("A-nu-bis wait-ing with scales in his hand,", STOP),
        ("fea-ther and heart on the edge of the sand.", WALK),
        ("O-si-ris reads e-very move that I planned,", ROLL),
        ("I told him, \"Judge me by what I let stand.\"", LEAN),
        ("Bricks on the back of the ones who came first,", ROLL),
        ("sweat in the mor-tar and dust in the thirst.", STOP),
        ("I pour the Nile out for e-very last verse,", WALK),
        ("break e-very chain and I bu-ry the curse.", LEAN))),
    ("Bridge", 65, 8, [
        (65, "E-ven the sun has to go un-der-ground,", "D5:3 D5:1 C5:2 Bb4:4 A4:2 Bb4 G4 | Bb4:3 A4:1 G4:10 r:2"),
        (67, "twelve gates of night and I don't make a sound.", "C5:3 Bb4:1 A4:2 G4:6 F#4:2 G4 | A4:3 G4:1 F#4:2 F#4:8 r:2"),
        (69, "What is a crown when the dust set-tles down?", "D5:3 Eb5:1 D5:2 C5:4 Bb4:2 C5 D5 | Eb5:3 D5:1 Bb4:10 r:2"),
        (71, "On-ly the name that the ris-ing sun found.", "C5:3 D5:1 C5:2 Bb4:6 A4:2 G4 | F#4:3 G4:1 A4:2 D5:8 r:2")]),
    ("Final chorus", 73, 16, hook(73, 1, 2, 3, 4, 5, 6, 7, 9)),
    ("Outro", 89, 8, [(89, "Pha-raoh's le-ga-cy...", "A4:3 Bb4:1 A4:2 G4 F#4:6 r:2 | r:16"),
                      (91, "car-ry my name", "G4:3 F#4:1 Eb4:2 D4:8 r:2 | r:16"),
                      (93, "in-to the sun.", "F#4:3 G4:1 A4:2 D5:10 | r:16")]),
]


def syllables(text):
    return [part for word in text.split() for part in word.split("-")]


def plain(text):
    return text.replace("-", "")


def check():
    for _, _, _, lines in SECTIONS:
        for bar, text, notes in lines:
            sung = [n for n in notes.split() if n != "|" and not n.startswith("r")]
            if len(sung) != len(syllables(text)):
                raise SystemExit(f"Bar {bar}: {len(syllables(text))} syllables but {len(sung)} notes: {text}")


def sheets(bpm):
    """The .lrc file (one time per line) and a page to read from."""
    bar_seconds = 4 * 60 / bpm

    def stamp(bar):
        hundredths = round((bar - 1) * bar_seconds * 100)
        return f"{hundredths // 6000:02d}:{hundredths % 6000 / 100:05.2f}"

    lrc = ["[ti:Pharaoh's Legacy]", "[ar:Sonarium]", f"[length:{stamp(97)}]"]
    page = ["# Pharaoh's Legacy", "", f"Original lyrics. {bpm} BPM, D Phrygian dominant. The time is where the bar of the first word starts.",
            "The channel \"Vocal guide\" in the project plays one note per syllable; unmute its mixer track to practise."]
    for name, first, length, lines in SECTIONS:
        page += ["", f"## {name} (bars {first} to {first + length - 1})", "", "| Time | Bar | Line |", "|---|---|---|"]
        for bar, text, _ in lines:
            lrc.append(f"[{stamp(bar)}]{plain(text)}")
            page.append(f"| {stamp(bar)} | {bar} | {plain(text)} |")
    return "\n".join(lrc) + "\n", "\n".join(page) + "\n"
