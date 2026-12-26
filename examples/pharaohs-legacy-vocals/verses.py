"""Fast verses for the vocal version of "Pharaoh's Legacy". Original lyrics.

Each line: first bar, then one group of syllables per beat. The syllables of a group share the beat evenly: four are running
sixteenths (9.7 syllables per second at 145 BPM), three are triplets. "." is a rest, "-" joins the syllables of a word, also
into the next group. What comes before "||" is the pickup before the first beat of the bar.
"""

VERSE_1 = [
    (25, "woke in a sar- | coph-a-gus, the | king of a me- | trop-o-lis, the | pop-u-lace is | drop-ping to the | floor in an a- | poc-a-lypse ."),
    (27, "scrib-ble hie-ro- | glyph-ics on the | cof-fin of a | crit-ic, it's ex- | pli-cit when I'm | spit-ting and the | lid is com-ing | off it . ."),
    (29, "ten thou-sand | char-i-ots | roll-ing and | phar-aohs are | hold-ing the | road to the | gold and the | throne . ."),
    (31, "bur-y the | bod-y, I'm | back with the | ar-my, I'm | break-ing the | lock on the | tomb and I'm | home . ."),
    (33, "sit-ting in the | pyr-a-mid, I'm | liv-ing in it, | kill-ing it, a | mil-lion in the | mid-dle of the | cit-y and I'm | feel-ing it ."),
    (35, "des-ert in my | veins and I'm de- | scend-ed from a | leg-end, I'm a | weap-on sent from | heav-en, I'm the | rea-son they get | threat-ened . ."),
    (37, "time | takes | ev-ery-thing it | touch-es but it | can't touch | me"),
    (39, ". . I'm the | mum-my with the || mon-ey and the | mem-o-ry of | ev-ery-bod-y | un-der me, the | en-e-my is | hun-gry but he's | noth-ing but a | num-ber . ."),
]

VERSE_2 = [
    (49, ". . A- || nu-bis is | wait-ing, he's | weigh-ing the | heart of the | king on a | scale with a | feath-er, he's | shak-ing ."),
    (51, ". . he's || look-ing at | me and I'm | look-ing at | him and the | scale does-n't | move and the | tem-ple is | quak-ing ."),
    (53, ". . . O- || si-ris has a | li-brar-y of | ev-ery lit-tle | lie I ev-er | told and ev-ery | line I ev-er | wrote, he keeps it | hid-den . ."),
    (55, ". . . I || told him I'm a | gi-ant and a | li-on in the | si-lence and a | ty-rant and a | ti-tan and the | sky is where my | eye is . ."),
    (57, "brick af-ter | brick on the | back of the | peo-ple who | built it with | blood on the | clay"),
    (59, ". . I || nev-er for- | get them, I | car-ry their | names in my | chest and I | say them each | day"),
    (61, "run-ning with the | sun, I'm com-ing | up a-bove the | rub-ble, I'm the | trou-ble in the | tun-nel, I'm the | thun-der and the | rum-ble, I'm the"),
    (63, "hun-ger in the | jun-gle, nev-er | hum-ble, nev-er | crum-ble, you can | bur-y me a | hun-dred times, I'm | get-ting up from | un-der . ."),
]

# For words the dictionary does not know, or says with one syllable more
PRONOUNCE = {"every": "EH1 V R IY0", "osiris": "OW0 S AY1 R IH0 S"}

# Speaking pitch of the beats of a line, and how far the syllables in between lie below: lines answer each other
CONTOURS = [("F#4", "D#4"), ("G4", "D#4"), ("F#4", "D4"), ("A4", "F#4"), ("G4", "D#4"), ("A4", "F#4"), ("G4", "D4"), ("F#4", "D4")]


def phrase(line, contour):
    """One line as a phrase for vocal.write: text with hyphens, and one note per syllable."""
    bar, source = line
    pickup, _, rest = source.rpartition("||")
    groups = [g for g in pickup.split("|") if g.strip()]
    before = len(groups)
    groups += rest.split("|")
    high, low = contour
    words, notes, joined = [], [f"r:{16 - 4 * before}"] if before else [], False
    for number, group in enumerate(groups):
        items = []
        for word in group.split():
            parts = [p for p in word.split("-") if p]
            for i, part in enumerate(parts):
                if part != ".":
                    if joined or i:
                        words[-1] += "-" + part
                    else:
                        words.append(part)
                joined = False
                items.append(part)
            joined = word.endswith("-")
        size = "" if len(items) == 4 else {1: "4", 2: "2", 3: "4/3"}[len(items)]
        last = number == len(groups) - 1
        for i, part in enumerate(items):
            key = "r" if part == "." else high if i == 0 and not last else low
            notes.append(f"{key}:{size or 1}")
    plain = {w.replace("-", "").strip(",.").lower() for w in words}
    known = "; ".join(f"{w} = {sounds}" for w, sounds in PRONOUNCE.items() if w in plain)
    return dict(bar=bar - (1 if before else 0), text=" ".join(words), notes=" ".join(notes), **({"pronounce": known} if known else {}))


def phrases(lines):
    return [phrase(line, CONTOURS[i % len(CONTOURS)]) for i, line in enumerate(lines)]
