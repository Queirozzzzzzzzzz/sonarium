# Project format (`.sonarium`), version 1

UTF-8 JSON, written by `src/project/ProjectSerializer.cpp`. `SonariumCli inspect <file>` prints one.

```jsonc
{
  "format": "sonarium-project", "version": 1, "app": "0.1.0",
  "nextId": 57,                     // the next free id
  "title": "Aqua Meadow", "bpm": 102, "beatsPerBar": 4, "swing": 0.1,
  "loop": { "enabled": false, "start": 0, "end": 15360 },
  "mixer":   [ { "id": 1, "name": "Master", "volume": 1, "pan": 0, "output": 0, "effects": [ … ],
                 "sends": [ { "target": 3, "amount": 0.5 } ] } ],  // the first is the master
  "samples": [ { "id": 9, "name": "Kick Deep", "path": "factory:Drums/Kick Deep.wav" } ],
  "channels": [ { "id": 10, "name": "Kick", "volume": 0.9, "pan": 0, "pitch": 0, "mixerTrack": 2, "sample": 9,
                  "instrument": { "id": 11, "type": "sampler", "params": { "root": 60 } } } ],
  "patterns": [ { "id": 12, "name": "Beat", "steps": 16,
                  "parts": [ { "channel": 10, "notes": [ { "id": 13, "start": 0, "length": 240, "key": 60, "velocity": 0.8 } ] } ] } ],
  "tracks":  [ { "id": 14, "name": "Track 1", "mixerTrack": 0 } ],
  "clips":   [ { "id": 15, "kind": "pattern", "track": 14, "source": 12, "start": 0, "length": 3840, "offset": 0 } ],
  "automations": [ { "id": 16, "target": 11, "param": "cutoff", "points": [ { "tick": 0, "value": 0.2, "curve": 0 } ] } ],
  "markers": [ { "id": 17, "tick": 0, "name": "Intro" } ]
}
```

- **Time** is in ticks: 960 per beat, 240 per step. **Keys** are MIDI numbers; 60 is C5. Volumes are linear gain.
- **Ids** are unique in the file and never reused, even after deletion.
- `key` ("C", "F#" or "Bb") and `scale` (its name, as in `SonariumCli describe scales`), only when the song has a scale. They guide the piano roll and reports; no note changes.
- Clip `kind`: `pattern` (repeats when longer than the pattern), `audio`, `automation`.
- Channels: `cutGroup` (1 to 16), only when the channel is in one; its notes end those of the whole group.
- Audio clips: `audioOffset` (seconds of the file to skip, from its end when reversed) and `gain`; written only when used:
  `speed`, `tempo` (the file's own BPM; the clip then follows the project), `pitch` (semitones), `keepPitch`, `reverse`,
  `fadeIn` and `fadeOut` (ticks).
- Automation values run from 0 to 1 over the parameter's range. Target 0 is the project (`param` "bpm").
- A compressor may have `sidechain`, the id of the mixer track it listens to; without it, its own.
- Automation of a hosted plugin has `param` "plugin:" + the id the plugin gives the parameter.
- Automation of a send has the mixer track as target and `param` "send:" + the id of the track it goes to.
- Hosted plugins have `type` "plugin" with `pluginId`, `pluginName` and `pluginState` (text).
- `controllers` (only when there are any): `{ "channel": 1, "controller": 21, "target": 11, "param": "cutoff" }`, a knob of a MIDI
  device that moves a parameter, named as in automation.
- `vocals` (only when there are any): `{ "id", "name", "engine": "soulx", "voice": "am_michael", "delivery": "rap", "transpose": 0, "track": 14, "phrases": [ … ] }`.
  A phrase: `{ "id", "start", "expression", "seed", "syllables": [ { "text": "Pha", "start": 0, "length": 720, "key": 57 }, { "text": "raoh's", "joined": true, … } ] }`; syllables
  count from the start of the phrase, `joined` continues the word before, `phonemes` (on its first syllable) replaces the dictionary. `take`, once rendered:
  `{ "clip", "made", "start", "length" }`: the audio clip, a fingerprint of what it was made from, and where it was put.
- Sample paths: `factory:` + name, relative to the project file, or absolute.

Readers fill in missing values, clamp numbers and drop dangling references, so a slightly wrong file still
opens. Files from a newer version are refused.

**To change the format:** an optional field whose absence keeps the old meaning can simply be added (and described
here). For anything else raise `currentVersion`, upgrade older documents in `migrate()`, add a test that
loads a document of the previous version, and update this page.
