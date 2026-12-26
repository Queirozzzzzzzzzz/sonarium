# Composing with SonariumCli

For AI agents and scripts that write, edit, check and export songs without the interface. This page and the
command-line tool are all you need; you do not have to read the source code. Everything works offline.

The tool is `build\release\SonariumCli_artefacts\Release\SonariumCli.exe`, below just `SonariumCli`. If it is missing:
`scripts\build.ps1 -Target SonariumCli`.

## Workflow

1. `SonariumCli describe --brief`: all commands, devices with parameters, sounds, presets and scales (about 14 KB; read it once).
   `describe pattern.write synth` gives the details of a few names. A project that exists: `inspect song.sonarium --summary`.
2. Write **one script** for the whole song (JSON, below).
3. `SonariumCli run song.json --save song.sonarium --midi song.mid`. A script is applied completely or not at all: if a command
   fails, nothing is written, a project that was there stays as it was, and the message says which command, part and bar to fix.
4. `SonariumCli check song.sonarium`: levels, balance, conflicts, gaps, arrangement. Improve the script and run it again.
5. `SonariumCli render song.sonarium song.wav` (or `.flac`, `.mp3`, `.mid`), with `--stems` one file per mixer track.

The project opens in Sonarium like any other, with every note, curve and effect editable.

`run` options: `--project in.sonarium` starts from a project instead of an empty one; `--import in.mid` adds a MIDI file before the script;
`--save`, `--render`, `--stems`, `--midi` write files; `--json` prints the ids behind the names of the script. **Without `--save` it is a trial run.**
`-` instead of a file name reads the script from the standard input. All commands exit with 0 on success and 1 on failure.

## A complete song

Run this first to see the parts work together: `SonariumCli run song.json --save song.sonarium`.

```json song.json
[
["project.set", {"title": "First Light", "bpm": 96, "key": "A", "scale": "Minor", "swing": 0.1}],
["mixer.add", {"name": "Hall", "effects": [{"type": "reverb", "params": {"size": 0.8, "mix": 1}}]}, "hall"],
["mixer.add", {"name": "Drums", "effects": [{"type": "compressor", "params": "$preset:Drum punch"}]}, "drums"],
["mixer.add", {"name": "Bass", "effects": [{"type": "compressor", "params": {"threshold": -26, "ratio": 5, "release": 90}}]}, "bassBus"],
["mixer.add", {"name": "Keys", "volume": 0.8, "effects": [{"type": "eq", "params": {"lowCut": 160}}]}, "keys"],
["device.set", {"device": "$bassBus.effect1", "sidechain": "$drums"}],
["mixer.send", {"track": "$keys", "target": "$hall", "amount": 0.3}],
["effect.add", {"track": "$master", "type": "limiter", "params": {"ceiling": -1}}],

["channel.add", {"instrument": "sampler", "name": "Kick", "sample": "factory:Drums/Kick Deep.wav", "mixerTrack": "$drums"}, "kick"],
["channel.add", {"instrument": "sampler", "name": "Snare", "sample": "factory:Drums/Snare Soft.wav", "mixerTrack": "$drums", "volume": 0.7}, "snare"],
["channel.add", {"instrument": "sampler", "name": "Hat", "sample": "factory:Drums/Hat Closed.wav", "mixerTrack": "$drums", "volume": 0.4}, "hat"],
["channel.add", {"instrument": "synth", "name": "Bass", "params": {"osc1Wave": "Sine", "osc2Wave": "Saw", "oscMix": 0.2, "cutoff": 700, "mono": "On", "glide": 60, "gain": 9}, "mixerTrack": "$bassBus"}, "bass"],
["channel.add", {"instrument": "synth", "name": "Pad", "params": "$preset:Sky Pad", "mixerTrack": "$keys", "volume": 0.5}, "pad"],
["channel.add", {"instrument": "fm", "name": "Bells", "params": "$preset:Electric Piano", "mixerTrack": "$keys"}, "lead"],

["pattern.write", {"name": "Beat", "bars": 2, "parts": [
  {"channel": "$kick", "steps": "x.....x.x.......|x..x....x.....x."},
  {"channel": "$snare", "steps": "....x.......x...|....x.......x.o3"},
  {"channel": "$hat", "steps": "x.o.x.o.x.o.x.o.", "repeat": 2, "humanize": 0.2}]}, "beat"],
["pattern.write", {"name": "Bass line", "bars": 4, "parts": [
  {"channel": "$bass", "notes": "A2:6 A2:2 C3:4 G2:4 | F2:6 F2:2 A2:8 | C3:6 C3:2 G2:8 | G2:6 G2:4 B2:6~"}]}, "bassline"],
["pattern.write", {"name": "Chords", "bars": 4, "parts": [
  {"channel": "$pad", "notes": "A4+C5+E5:16 | F4+A4+C5 | G4+C5+E5 | G4+B4+D5", "velocity": 0.6}]}, "chords"],
["pattern.write", {"name": "Melody", "bars": 4, "parts": [
  {"channel": "$lead", "notes": "E6:3 D6:1 C6:4 A5:6 r:2 | C6:3 D6:1 C6:2 A5 F5:8 | G5:4/3 A5 C6 E6:4 D6:2 C6 G5:4 | B5:6 C6:2 D6:8"}]}, "melody"],

["clips.place", {"rows": [
  {"source": "$chords", "track": "$track1", "bars": "1-16"},
  {"source": "$beat", "track": "$track2", "bars": "5-12"},
  {"source": "$bassline", "track": "$track3", "bars": "5-16"},
  {"source": "$melody", "track": "$track4", "bars": "9-16"}]}],
["automation.write", {"target": "$pad.device", "param": "cutoff", "track": "$track5", "curve": "1:400 5:4000^0.4 13:4000 17:300"}],
["marker.add", {"bar": 1, "name": "Intro"}], ["marker.add", {"bar": 5, "name": "Verse"}], ["marker.add", {"bar": 13, "name": "Outro"}]
]
```

## Scripts

A script is a list of entries `["command", {arguments}, "name"]`. The name is optional; `$name` later stands for the id the command returned, and
`$name.device` or `$name.effect1` for another id it returned (`channel.add` returns `device`, `mixer.add` returns `effect1`, `effect2`…).
The longer form `{"command": …, "args": …, "as": …}` means the same.

| Name | Is |
|---|---|
| `$master`, `$pattern`, `$track1` to `$track12` | what an empty project has: the master, one empty pattern, twelve playlist tracks |
| `$channel:Kick`, `$channel:Kick.device` | the channel called Kick, and its instrument |
| `$mixer:Drums`, `$mixer:Drums.effect1` | a mixer track, and its first effect |
| `$pattern:Verse`, `$track:Lead`, `$vocal:Lead`, `$sample:Rain`, `$automation:Sweep`, `$marker:Chorus` | anything else in the project |
| `$preset:Sky Pad` | as `params`: a preset. To change some of it, follow with `device.set` |

If two things have the same name, or none has it, the error lists what there is. Relative sample paths start at the script's folder.

## Notes as text

**Middle C, MIDI key 60, is `C5`** (as in FL Studio). A bass around 50 Hz is `G2`, a lead is around `C6`. Sharps and flats: `F#5`, `Bb4`.

`notes`, one word per note; lengths in steps (sixteenths), 16 to a 4/4 bar:

| Text | Meaning |
|---|---|
| `D5:4` | D5, 4 steps long. The length stays for the following notes until changed: `D5:4 E5 F5` |
| `D5:0.5`, `D5:4/3` | shorter than a step; a third of a beat (triplets) |
| `r:8` | rest |
| `D4+F#4+A4:16` | chord |
| `D5:4@0.5` | velocity 0 to 1, for this note only. `velocity` of the part sets it for all |
| `D5:4!` | accent |
| `D2:6~ A2:2` | runs into the next note; with `mono` and `glide` on the instrument, it slides |
| `\|` | checks that a bar ends here. Use it: it finds counting mistakes at once |

`steps`, one character per step: `x` hit, `X` accent, `o` soft, `2` to `9` that many hits within the step (rolls), `.` nothing, `|` checks the bar;
spaces are ignored. `pitch` sets the note (C5 if omitted), `length` its length in steps.

Order after a note: length, velocity, accent, slide. Options of a part: `at` (start in steps; `0.06` plays a clap slightly late), `repeat`,
`transpose` (semitones), `humanize` (0.1 to 0.3 for played instruments; the result is the same each time), `velocity`.

## Common tasks

| Task | How |
|---|---|
| Write notes | `pattern.write` with one part per channel. Several parts for one channel add up. A pattern has up to 1024 steps (64 bars of 4/4) |
| Change notes of some channels | `pattern.write` with `"pattern": "$pattern:Verse"`: replaces the named channels only. `"keep": true` adds |
| Change single notes | `inspect song.sonarium --pattern Verse` shows ids, then `notes.set`, `notes.remove`, `notes.transform` |
| Arrange | `clips.place`, one row per pattern and track: `"bars": "1-8 17-24 31"`. Shorter patterns repeat to fill the range; longer ones are cut |
| Audio, for example a riser | `sample.add`, then `clips.add` in ticks: 960 per beat, so a length of s seconds is `s × bpm × 16`. Give the playlist track a `mixerTrack` |
| Automation | `automation.write`: `"bar:value^bend"`, values in the parameter's unit. Targets: a device (`$pad.device`, `$drums.effect1`) a channel or mixer track (`volume`, `pan`), or 0 for the tempo (`bpm`) |
| Slides (808, lead) | `"mono": "On", "glide": 70` on the sampler or synth, and `~` in the notes |
| Kick ducks the bass | a compressor on the bass track, then `device.set` with `"sidechain": "$kickTrack"` |
| Hats that cut each other | the same `cutGroup` on both channels |
| Reverb for several tracks | a mixer track with a reverb at `"mix": 1`, and `mixer.send` to it |
| Import | `run edit.json --import tune.mid --save tune.sonarium`. Imported channels keep their names |
| Edit a project | `run edit.json --project song.sonarium --save song.sonarium`, using `$channel:` and similar names |

```json edit.json
[
["channel.set", {"channel": "$channel:Snare", "volume": 0.8}],
["device.set", {"device": "$channel:Bass.device", "params": {"cutoff": 900}}],
["pattern.write", {"pattern": "$pattern:Beat", "parts": [{"channel": "$channel:Hat", "steps": "x.xxx.x.x.xxx.3.|x.xxx.x.x.x.4..."}]}]
]
```

`SonariumCli run edit.json --project song.sonarium --save song.sonarium`

## Vocals

Offline voices that rap, sing or speak. `SonariumCli vocals status` says whether they are installed; if not, a person has to run `scripts\install_vocals.ps1` once.
Lyrics can be written without them.

```json vocals.json
[
["mixer.add", {"name": "Voice", "effects": [{"type": "eq", "params": {"lowCut": 100}}, {"type": "compressor", "params": {"threshold": -20, "ratio": 3}}]}, "voiceBus"],
["vocal.addTrack", {"name": "Lead", "engine": "soulx", "voice": "am_michael", "delivery": "rap"}, "lead"],
["track.set", {"track": "$lead.track", "mixerTrack": "$voiceBus"}],
["vocal.write", {"vocal": "$lead", "phrases": [
  {"bar": 9, "text": "Pha-raoh's le-ga-cy, gold in my veins", "notes": "A4:3 Bb4:1 A4:2 G4 F#4:4 r:4 | G4:3 F#4:1 D#4:2 G4:8"},
  {"bar": 11, "text": "xy-lo morn-ing", "notes": "A4:2 A4 G4:4 F#4:8", "pronounce": "xylo = Z AY1 L OW0"}]}]
]
```

1. `SonariumCli run vocals.json --project song.sonarium --save song.sonarium`. The output of `vocal.write` lists `unknownWords`: give them a `pronounce`, or the phrase is refused.
2. `SonariumCli vocals render song.sonarium --save song.sonarium` renders what is new or changed and places it as clips. On a notebook this takes 4 to 12 seconds for each second
   of voice, so allow minutes. If it is interrupted, run it again: finished phrases are kept.
3. `SonariumCli inspect song.sonarium --summary` lists phrases with ids and state; `check` warns about missing and outdated takes.
4. Change a phrase with `vocal.setPhrase`, or ask for another take: `vocals render song.sonarium --save song.sonarium --phrases 31,32 --seed 5`.

| Need | How |
|---|---|
| One note for each syllable | divide words with hyphens. Without hyphens a word is divided by the dictionary if the notes ask for it |
| Words on a melody that exists | `vocal.fromNotes` with the `channel` and one line of `text` per phrase |
| Lyrics without rhythm, `.txt` or `.lrc` | `SonariumCli vocals import song.sonarium lyrics.lrc --save song.sonarium`: even syllables, to be refined |
| Delivery | `rap` keeps to the pitch of speech around the notes: write them within about a fifth, falling at the end of a line. `sung` follows them exactly |
| Fast and clear, for a draft | `"engine": "kokoro"` |
| Doubles and ad-libs | another vocal track with the same phrases, another `seed`, its own playlist and mixer track, quieter and panned |
| Fast rap | one note per sixteenth (`1`) or triplet (`4/3`), stressed syllables on the beats, a rest of one or two sixteenths after each two bars. Up to 10 syllables per second work. Long words with open syllables and rhymes inside the line (`pop-u-lace is / drop-ping to the`) stay clearer than many short words. `examples/pharaohs-legacy-vocals/verses.py` has 16 such lines |
| Clear words | leave a sixteenth of rest before a new line; listen, and try other seeds for what fails |

Listen before rendering a whole song: `SonariumCli vocals preview song.sonarium take.wav --phrase 31`.

## Reading `check`

`errors` must be fixed (clipping, silence, missing files); the exit code is 1 while there are any. `warnings` are advice.

| Field | Good to know |
|---|---|
| `mix.lufs`, `mix.peakDb` | loudness and highest peak. About −14 LUFS is a calm mix, −9 a loud club mix; keep the peak below −0.5 dB |
| `mix.peakToLoudness` | below about 7 dB the mix is squashed. Around 10 to 14 has punch |
| `bands` | share of each frequency range in the whole energy, in dB (`bandsHz`). The low bands lead in bass-heavy styles; the top one near −14 is bright, below −25 dull |
| `sections` | loudness between markers. Set markers: a chorus should be louder than the verse before it |
| `tracks` | what each mixer track adds. A track more than 20 LUFS below the mix is hardly heard |
| `lowEnd` | pairs of tracks that are strong below 120 Hz at the same time; `sumDb` well below 0 means that they cancel |
| `gainReduction` | how hard compressors and limiters work. More than 6 dB on average is too much, except for ducking |
| `arrangement` | `differentBars` out of `barsWithNotes` shows how much repeats; `outsideScale` lists notes not in the song's scale |

These are measurements, not ears: they find faults, but do not say whether the music is good. Let a person listen.

## Better music

- Write a tune with a shape: a short motif, an answer, a high point, a resting note. Reuse it with a different ending rather than copying the bars.
- Give each section its own drums, bass rhythm and density. Take something away before a chorus; an empty bar before a drop is stronger than another layer.
- Vary the last bar of every 4 or 8: a fill, a roll, a missing kick.
- Let bass and kick share their rhythm, and leave gaps where the voice or lead sings.
- Hold long melody notes on tones of the chord; semitones against it only in passing.
- Ghost hits (`o`), accents, `humanize` and a little `swing` make a beat breathe.

## Few tokens

- One script per song, one `pattern.write` per section with all its channels, one `clips.place` for the arrangement.
- `describe --brief` once; `inspect --summary` instead of `inspect`; errors tell the valid names, so do not look them up first.
- For long songs, let a small program write the script. `examples/pharaohs-legacy/compose.py` does (96 bars, 2:40, plain Python):
  phrases as variables, chords from a table, clips computed from bars.

## Limits

- **Undo** belongs to an open project in the interface or a `Session`, where a script is one step. It is not stored in files, so it does not reach
  from one `run` to the next: save to a new name to keep the old version.
- One tempo and `beatsPerBar` in quarter notes; the tempo can be automated, the meter cannot change.
- `--import`: MIDI music that fits into one pattern (64 bars) becomes a pattern named after the file and is not on the playlist yet: use `clips.place`.
  Longer songs are placed on the playlist.
- `$pattern` is the empty pattern of a new project. Write into it, or remove it with `pattern.remove`.
- Vocals are English, with preset voices. A recorded voice goes in with `sample.add` and `clips.add`.
