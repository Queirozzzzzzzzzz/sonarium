# Progress

Read this, then [CLAUDE.md](../CLAUDE.md), before continuing. [FEATURES.md](FEATURES.md) lists what
works, [ROADMAP.md](ROADMAP.md) what comes next.

## State on 26 December 2026

**The vocal milestone is closed and the session ended here.** Nothing is half done. A person heard the song: the vocals are acceptable for the current
models, but fast rap sounds like normal rap sped up, and the voices lack expression, personality and natural flow
([VOCALS.md](VOCALS.md#what-a-listener-said)). Everything is committed locally; nothing was pushed.

**The whole workflow of the plan passes** as an automated test that clicks through the real panels
(`tests/UiTests.cpp`): load a sound and an instrument, compose, edit notes, arrange, play, mix, save,
reopen, render. Everything the plan marked as essential or important is done. From the optional part:
VST3 hosting, latency compensation, stretching, pitch, slicing, sidechain, stems, templates, knob
recording, mono and glide, cut groups for hi-hats.

| Area | State |
|---|---|
| Model, commands, undo, project files, command-line tool | done, tested |
| Engine, sampler, slicer, two synths, 12 effects, export | done, tested |
| VST3 hosting | done, tested with two plugins built from JUCE's examples, none of them commercial |
| Interface | done, tested with simulated input, tens of thousands of random clicks and drags, screenshots and key presses sent to the real program |
| Themes | glass (Aero or standard, light or dark) and an optional flat black one; all five drawn in every panel by a test |
| Real audio device, output muted | 240 s of the demo song: no dropouts, 8 % CPU at 10 ms. The whole program, drawing included, uses about half a processor core while playing |
| Composing from the command line ([AI_COMPOSITION.md](AI_COMPOSITION.md)) | done, tested; the examples of that page were run literally |
| Example song `examples/pharaohs-legacy` | done, measured, **not heard by anyone yet** |
| Vocals ([VOCALS.md](VOCALS.md)) | done and tested on this notebook; quality limited by the models; CUDA untested |
| Example with vocals `examples/pharaohs-legacy-vocals` | heard by a person: acceptable for the current models, fast rap and expression are weak |
| Recording | tested with synthetic input only |

### Test results

On the development PC, 26 December 2026, Release build. All 12 categories pass:

| Category | Checks | Category | Checks |
|---|---|---|---|
| Commands | 439 | Realtime | 4 |
| Project | 39 | Session | 941 |
| Midi | 26 | Plugins | 43 |
| Engine | 491 | Fuzz | 25,203 |
| Devices | 335 | Ui | 453 |
| Render | 62 | Vocals | about 205 |

- **AddressSanitizer:** the same categories pass without a memory error, except Realtime and Plugins, which were not repeated after the vocals were added.
- **Longer runs:** 133,000 checks of random commands and 18,000 random clicks, drags and keys in all panels with vocals, without a fault.
- **Seen once, not explained:** under AddressSanitizer the Session tests once stood still inside the Windows DLL loader, in
  `CopyFileW`, with none of Sonarium's locks involved. It did not come back.

### Latest milestone: vocals

- `src/vocals` (engines in a second process, cache, timing), `vocal.*` commands, `SonariumCli vocals`, the Vocals window (F3), Options > Vocal engines, `scripts/install_vocals.ps1`.
- Measured here: about 4 s of work for each second of voice with SoulX-Singer on Iris Xe, 13 on the processor for a short line; no dropouts while a song plays.
- After the short samples a person chose Michael, rapped verses, sung hooks, and asked for much faster rap. `examples/pharaohs-legacy-vocals/compose.py` has new verses at up to 9.7 syllables per second.
  It only reads the original example. Audio and takes are not in git (150 MB); the script makes them again.
- For that, `Delivery` got four additions: words between beats follow speech, dense lines are performed slower and tightened, takes are moved onto the beat, long sung words are divided.
- Heard on 26 December: see the state above. Ways to improve are listed in [VOCALS.md](VOCALS.md#possible-improvements).
- `check` on the song: no errors, four warnings about voices and drums competing below 120 Hz, −14.1 LUFS, peak −0.8 dB.

### Resuming

1. Build and test: `scripts\build.ps1 -Test`.
2. Open `examples/pharaohs-legacy-vocals/Pharaoh's Legacy (vocals).sonarium`. Takes and exports are ready; playing them needs no engine.
3. Choose the next item: the vocal ideas above, or [ROADMAP.md](ROADMAP.md). For vocals, start with the same few fast lines at less tightening and compare by ear.

**The audio of the song exists only on this computer.** The folders `Pharaoh's Legacy (vocals) samples/` (56 takes) and `export/` (the mix, voices
alone, music alone) beside the project are not in git. Back them up before cleaning the working tree (`git clean -x` deletes them). `compose.py` can
make them again with the engines, but it **saves over the project**, so edits made by hand would be lost: copy the project first.

The sample paths of the committed project are relative. Saving it in Sonarium or with the tool stores the eight sounds of the original example
as absolute paths again, because only files inside the project's folder are stored relative; check the diff before committing it.

### Before that: composing without the interface

- New commands `pattern.write`, `clips.place`, `automation.write`; key and scale of a song; scripts name existing items (`$channel:Kick`).
  The notation is read by `src/commands/Notation`; `SonariumCli check` is `src/ai/ProjectReport`; `describe --brief` is `src/ai/Describe`.
- `examples/pharaohs-legacy/compose.py` writes sounds, lyrics, script, project and MIDI file, and with `--audio` the WAV files in `export/` (656 MB, not in git).
  Two runs give the same project. MIDI export and import keep all 5,311 notes. The real program played the first bars without dropouts.
- `check` on that song: no errors or warnings, −12.2 LUFS, peak −0.8 dB, choruses 1.6 to 3.1 dB louder than the verses next to them.
- Not done: undo between two runs of the tool, as files hold no history.

## Checklist for a person

Nothing here could be checked by a program or without disturbing the night:

1. **Listen** to `examples/pharaohs-legacy` (groove, 808 slides, sound of the oud and the ney, vocal guide), the demo song, the four templates, the factory sounds and each preset. Clicks, harshness, wrong
   balance? Levels were set by measurement only.
2. **Vocals:** render a few lines in the Vocals window. Does editing syllables feel right? (The song itself has been heard.)
3. **Play and edit** for ten minutes. Do dragging, scrolling and snapping feel right?
4. **Record** a microphone: choose the input in Options > Settings > Audio, arm with the record button, play.
   Does the take land on the beat? Try the count-in too.
5. **MIDI keyboard:** play a channel with pedal and pitch wheel, link a knob (right click a control), record notes.
6. **Record knob movements** (right click the record button) with the mouse and the wheel while the song plays.
7. **Mono and glide** in the synthesizers: does a played bass line feel right?
8. **ASIO**, if you have a driver.
9. **Your own VST3 plugins:** Options > VST3 plugins. Open windows, automate a parameter, save, reopen.
10. **Smart App Control** (below): does the packaged `Sonarium.exe` start on this PC and on another one?

## Known problem: Smart App Control

Windows Smart App Control is **on** on the development PC. It judges every new unsigned executable by
its hash and blocks some builds ("Permission denied" in Git Bash, "Application Control policy has
blocked this file" in PowerShell). The verdict differs from build to build and is not caused by the
code. It was deliberately left alone: turning it off is the owner's decision, and signing the
executable is the proper fix for distribution.

## Lessons that cost time

- Values from `session.project()` are stale after any command. Copy what you need first.
- An `Engine` and a `Session` are large. The program keeps them on the heap; the tests have a stack of 16 MB for them.
  A stack overflow shows as exit code 127 without output.
- A plugin's state is read a moment after its last change, so that the audio side has the new values. Saving
  and undo read it at once.
- Peak functions skip NaN, so a level check can pass on broken sound. Use `isFinite` or `Engine::invalidBlocks()`.
  One division by zero in a fade once silenced the demo song after five seconds while every test passed.
- Tests that clean up must only ever delete inside the temporary folder. A test run with `SONARIUM_VOCALS` set once deleted the installed engines (1.4 GB to
  download again). `tests/Main.cpp` now hides that folder, and `removeMadeUpFiles` checks where it deletes.
- Do not edit sources while a build runs in the background: a mix of old and new files fails in ways that look like bugs.
- Ids start again in every project. Whatever a panel remembers by id has to be dropped in `projectClosing()`.
- On Windows, JUCE forgets the right mouse button before a button's click callback. Use `ButtonWithMenu`.
