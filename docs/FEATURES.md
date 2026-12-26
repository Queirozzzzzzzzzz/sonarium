# Features

**Done** means implemented, reachable in the interface and covered by an automated test or, where noted,
by a checked run. Nothing in the interface is a placeholder: what is missing here is absent there too.

## Core workflow

| Feature | State | Notes |
|---|---|---|
| Create, open, save, save as, recent projects | Done | Versioned JSON, atomic writes |
| Undo and redo | Done | 500 steps; one gesture is one step; a history to go back several at once |
| Autosave and recovery after a crash | Done | Tested by killing a process |
| Save with samples (portable project folder) | Done | |
| Four templates and your own | Done | File > New from template |
| Missing samples and plugins are reported, samples can be located again | Done | |
| Channel rack with step sequencer | Done | Steps are ordinary notes, shared with the piano roll |
| Piano roll | Done | Chords, key and scale of the song, ghost notes, velocities, quantize, legato, strum, chop, arpeggiate, reverse, humanize |
| Patterns | Done | Add, copy, move, rename, recolour, any length up to 64 bars |
| Playlist with pattern, audio and automation clips | Done | Draw, select, slice, mute, snap, make unique; markers; tracks reordered by dragging |
| Mixer | Done | Up to 10 effects per track, moved or copied by dragging (Ctrl copies), routing to any track, sends, solo, meters |
| Transport | Done | Pattern and song mode, loop region, metronome, count-in, tap tempo, 20 to 400 BPM |
| Browser with preview | Done | Factory sounds, own folders, instruments, effects, plugins, presets |

## Sound

| Feature | State | Notes |
|---|---|---|
| Sampler, Aqua Synth (2 oscillators, unison, filter, LFO), Crystal FM (3 oscillators) | Done | 25 presets for the synthesizers, of similar loudness; arrows step through them |
| Cut groups for channels | Done | A closed hat ends the open one, with a fade of 8 ms; also ends the notes of plugins |
| Mono mode and glide for the sampler and both synthesizers | Done | Overlapping notes slide without a new attack |
| Sampler start, end and loop (forward with a blend, or ping-pong), set on the waveform | Done | |
| Slicer | Done | Cuts at hits or into equal parts, writes the matching pattern |
| Equalizer, compressor, limiter, gate, reverb, delay, filter, chorus, phaser, saturator, lo-fi, stereo tool | Done | Each measured by a test |
| Sidechain input for the compressor | Done | From any track that does not depend on it |
| Spectrum in the equalizer, gain reduction of compressor and limiter | Done | |
| Automation of every built-in and plugin parameter, volume, panning, send level and tempo | Done | Curved segments |
| Recording knob, fader and pitch wheel movements into automation clips | Done | Options > Record knob movements, or right click the record button. Replaces only the part of an older curve that it covers. Not for plugin windows |
| Audio clips: volume, fades, pitch, speed, reverse, follow the tempo | Done | Prepared in the background, never on the audio thread |
| VST3 instruments and effects | Done | Separate scan process, own window, state in undo and project, latency compensation |
| Audio and MIDI devices that come and go while Sonarium runs | Done | Tested with simulated devices |
| Audio recording | Partial | Tested with synthetic input; not yet with a real microphone |
| MIDI recording from a keyboard | Partial | Tested with simulated notes; no MIDI device was available |
| Pitch of a channel, automatable | Done | Plugins follow up to 2 semitones, through their pitch wheel |
| Knobs of MIDI devices linked to controls, sustain pedal, pitch wheel | Partial | Tested with simulated messages; no MIDI device was available |
| Rendering clips to an audio clip | Done | With their instruments and effects, in the background; the originals are muted |
| Factory sounds | Done | 44, all synthesized for Sonarium by `scripts/make_factory_samples.py` |
| Swing | Done | Global |

## Vocals

| Feature | State | Notes |
|---|---|---|
| Rapped, sung and spoken vocals, offline | Done | Two optional engines, 20 English voices; [VOCALS.md](VOCALS.md). Heard by one person: acceptable, with little expression or personality |
| Fast rap, up to about 10 syllables per second | Done | Dense lines are performed slower and tightened onto the beat. It sounds like slower rap sped up, and some words are slurred |
| Lyrics: typed, pasted, from .txt and .lrc files, or on the notes of a channel | Done | Hyphens divide syllables; no text generator |
| Editing time, length, pitch, pronunciation and expression of each phrase | Done | Vocals window (F3) |
| Rendering in the background with progress and cancel; finished phrases are kept | Done | In a process of its own |
| Takes as audio clips with mixer effects and automation | Done | Changed phrases are shown as outdated |
| Processor, Vulkan or CUDA, chosen automatically or by hand | Partial | **CUDA is untested**: no NVIDIA card was available |

## Files

| Feature | State | Notes |
|---|---|---|
| Export WAV (16, 24, 32-bit), FLAC, MP3, stems | Done | MP3 uses the encoder that is part of Windows |
| MIDI import and export | Done | Notes and tempo. Songs longer than 64 bars become several patterns in the playlist |
| WAV, AIFF, FLAC, OGG, MP3 as samples | Done | Decoded into memory |

## Interface

| Feature | State | Notes |
|---|---|---|
| Frutiger Aero theme, light and dark, accent colour | Done | |
| Windows 7 Aero mode | Done | On at first; View menu |
| Black theme: flat and modern, without glass | Done | Optional; View menu or Settings |
| Guide and shortcut list in the Help menu | Done | |
| Movable, resizable, snapping internal windows; layout is remembered | Done | Not detachable to another monitor, apart from plugin windows |
| Customizable shortcuts | Done | |
| Screen readers | Partial | Buttons, menus and knobs have names; the note and clip grids do not |

## For AI agents

| Feature | State | Notes |
|---|---|---|
| Command API with typed schemas, validation and undo | Done | `SonariumCli describe` |
| Scripts that apply all or nothing | Done | `SonariumCli run`; short form, and existing items by name (`$channel:Kick`) |
| Notes, rhythms, arrangements and automation as short text | Done | `pattern.write`, `clips.place`, `automation.write`; [AI_COMPOSITION.md](AI_COMPOSITION.md) |
| MIDI in and out, stems and dry runs from the command line | Done | `SonariumCli run --import --midi --stems` |
| Report on faults, loudness, frequency balance, bass conflicts, compression and arrangement | Done | `SonariumCli check`. Measurements, not a judgement of the music |
| Example song written with the command-line tool | Done | `examples/gravity-collapse`: dark trap and trip-hop, automated drive, tone and levels |
| Vocals from lyrics and notes, rendered from the command line | Done | `vocal.write`, `SonariumCli vocals render` |
| Inspecting and rendering without the interface | Done | Includes VST3 plugins |
| Inference, chat, generation | Not started | Design in [AI_INTEGRATION.md](AI_INTEGRATION.md) |

## Known limitations

- **The executable is not signed.** Smart App Control blocks some unsigned builds, chosen per file, and
  SmartScreen may warn. Signing is the fix; see the [roadmap](ROADMAP.md).
- Plugins run inside Sonarium. A plugin that crashes while playing takes the program down; the
  recovery copy then holds the work.
- Only 64-bit VST3. No VST2, AU, CLAP or 32-bit plugins.
- Audio files are kept in memory, so very long recordings need much of it.
- Clips that follow the tempo use the project's tempo, not tempo automation.
- Stretching is meant for loops and voices; full mixes at extreme speeds have audible artefacts.
- One time signature per project.
- Recording notes does not record the pitch wheel. Record it afterwards with "Record knob movements" while the song plays.
- The mixer runs on one processor core.
- Vocals: English only, preset voices only, nothing above 12 kHz, some syllables are slurred, fast rap
  sounds sped up and delivery is flat ([VOCALS.md](VOCALS.md#what-a-listener-said)).
- Undo history is not saved with the project.
- Not tested: how it sounds and feels to a person, ASIO, commercial plugins, real microphones and MIDI keyboards.
