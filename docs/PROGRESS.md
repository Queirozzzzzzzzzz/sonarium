# Progress

Newest state first. Read this, then `CLAUDE.md`, before continuing.

## State on 24 December 2026, 22:25

**The P0 workflow passes end to end** as an automated test that clicks through the real panels
(`tests/UiTests.cpp`): load a sound and an instrument, compose, edit notes, arrange, play, mix,
save, reopen, render.

| Area | State |
|---|---|
| Model, commands, undo, project files, CLI | done, tested |
| Audio engine, sampler, synth, 8 effects, export (WAV, FLAC, MP3, stems) | done, tested |
| Interface: themes, browser, rack, piano roll, playlist, mixer, device editors, settings, export | done, tested with simulated input |
| Audio on the real device (muted) | 20 s of the demo song without dropouts, 9 % CPU at 10 ms |
| Recording | tested with synthetic input only |
| VST3 hosting | not started |

## Known problem: Smart App Control

Windows Smart App Control is **on** on the development PC. It judges every new unsigned executable by
its hash and blocks some builds ("Permission denied" in Git Bash, "Application Control policy has
blocked this file" in PowerShell). The verdict differs from build to build and is not caused by the
code. It was deliberately left alone: turning it off is the owner's decision, and signing the
executable is the proper fix for distribution.

## Next

VST3 hosting, documentation, code review, AddressSanitizer run, clean build, package.
