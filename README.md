# Sonarium

A free, offline music workstation for Windows with a Frutiger Aero look. Patterns, a step sequencer,
a piano roll, a playlist, a mixer, built-in instruments and effects, and VST3 plugins. No account, no
subscription, no telemetry. Licensed under the [AGPLv3](LICENSE).

## Run

Unzip `Sonarium-<version>-win64.zip` and start `Sonarium.exe` (Windows 10 or 11, 64-bit). Nothing is
installed. Settings, recovery copies and the factory sounds are kept in `%APPDATA%\Sonarium`.

The executable is not signed yet. Windows SmartScreen may ask for confirmation, and **Smart App
Control, where it is on, may refuse to start it**. See [known limitations](docs/FEATURES.md#known-limitations).

## Make a first song

1. **File > New project** opens a drum kit and a synth; **New from template** has four styles to build on. Or drag sounds from the browser on the left into
   the channel rack.
2. Click steps in the **channel rack** (F6). Right click removes them.
3. Select the synth and draw notes in the **piano roll** (F7). Drag to move, drag the right edge to
   resize, right click to delete.
4. Pick a pattern in the **playlist** (F5) and click to place it. Switch PAT to SONG at the top and press
   the space bar.
5. Balance the tracks and add effects in the **mixer** (F9).
6. Save with Ctrl+S, export with Ctrl+R.

**File > Open demo song** shows all of this in use. **Help > Guide** ([docs/GUIDE.md](docs/GUIDE.md)) explains the
mouse gestures, recording and plugins. F1 lists every shortcut and lets you change it.
Windows 7 Aero mode is on at first; switch it in the View menu. **View > Black theme** replaces the glass with a flat,
modern look in black.

## Vocals (optional)

Sonarium can rap, sing and speak your lyrics with AI voices that run on your computer, offline. `install_vocals.ps1` downloads the
free engines once (about 1.4 GB); then open the Vocals window (F3). See [Vocals](docs/VOCALS.md) for licences, speed and limits.

## Build

Needs Visual Studio 2022 Build Tools with the C++ workload (which includes CMake and Ninja), Git, and
an internet connection the first time, to download JUCE.

```powershell
scripts\build.ps1            # build\release\Sonarium_artefacts\Release\Sonarium.exe
scripts\build.ps1 -Test      # and run the tests
scripts\build.ps1 -Package   # and create dist\Sonarium-<version>-win64.zip
```

## Documentation

[Guide](docs/GUIDE.md) · [Vocals](docs/VOCALS.md) · [Architecture](docs/ARCHITECTURE.md) · [Features](docs/FEATURES.md) · [Roadmap](docs/ROADMAP.md) ·
[Design system](docs/DESIGN_SYSTEM.md) · [Decisions](docs/DECISIONS.md) · [Testing](docs/TESTING.md) ·
[AI integration](docs/AI_INTEGRATION.md) · [Project format](docs/PROJECT_FORMAT.md) · [Progress](docs/PROGRESS.md)
