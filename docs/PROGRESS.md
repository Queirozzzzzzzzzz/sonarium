# Progress

Read this, then [CLAUDE.md](../CLAUDE.md), before continuing. [FEATURES.md](FEATURES.md) lists what
works, [ROADMAP.md](ROADMAP.md) what comes next.

## State on 24 December 2026, 23:30

**The P0 workflow passes end to end** as an automated test that clicks through the real panels
(`tests/UiTests.cpp`): load a sound and an instrument, compose, edit notes, arrange, play, mix, save,
reopen, render. All P1 items of the plan are done, and from P2: VST3 hosting, latency compensation,
stretching, pitch, slicing, sidechain and stems.

| Area | State |
|---|---|
| Model, commands, undo, project files, command-line tool | done, tested |
| Engine, sampler, slicer, two synths, 12 effects, export | done, tested |
| VST3 hosting | done, tested with two plugins built from JUCE's examples, none of them commercial |
| Interface | done, tested with simulated input and screenshots |
| Real audio device, output muted | 20 s of the demo song: no dropouts, 6 to 9 % CPU at 10 ms |
| Recording | tested with synthetic input only |

## Checklist for a person

Nothing here could be checked by a program or without disturbing the night:

1. **Listen** to the demo song, the factory sounds and each preset. Clicks, harshness, wrong balance?
2. **Play and edit** for ten minutes. Do dragging, scrolling and snapping feel right?
3. **Record** a microphone: choose the input in Options > Settings > Audio, arm with the record button, play.
   Does the take land on the beat? Try the count-in too.
4. **MIDI keyboard:** play a channel, then record notes.
5. **ASIO**, if you have a driver.
6. **Your own VST3 plugins:** Options > Scan plugins. Open windows, automate a parameter, save, reopen.
7. **Smart App Control** (below): does the packaged `Sonarium.exe` start on this PC and on another one?

## Known problem: Smart App Control

Windows Smart App Control is **on** on the development PC. It judges every new unsigned executable by
its hash and blocks some builds ("Permission denied" in Git Bash, "Application Control policy has
blocked this file" in PowerShell). The verdict differs from build to build and is not caused by the
code. It was deliberately left alone: turning it off is the owner's decision, and signing the
executable is the proper fix for distribution.

## Lessons that cost time

- Values from `session.project()` are stale after any command. Copy what you need first.
- An `Engine` is large. Tests keep it on the heap; dozens on one stack overflow it (exit code 127 without output).
- A plugin's state is read a moment after its last change, so that the audio side has the new values. Saving
  and undo read it at once.
- Peak functions skip NaN. Use `isFinite`.
