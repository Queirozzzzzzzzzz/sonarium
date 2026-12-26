# Testing

`scripts\build.ps1 -Test` builds and runs everything. The test program also runs single categories:
`SonariumTests.exe Engine Ui`.

| Category | Checks |
|---|---|
| Commands | validation, undo, merging, transactions, scripts, notation, names in scripts |
| Project | save and load give an identical project, repair of damaged files, portable samples |
| Midi | MIDI files survive a round trip |
| Engine | exact note timing, loops, tempo changes, swing, automation, mute and solo, clips |
| Devices | sampler, synth and each effect, measured |
| Render | WAV, FLAC, MP3, stems; the report of `SonariumCli check` finds clipping, silence, conflicts and gaps |
| Realtime | no allocation in `Engine::process`; speed |
| Session | selection, recovery after a killed process, recording notes, audio, knobs and the pitch wheel from synthetic input, audio devices that are unplugged (simulated), MIDI pedal, wheel and controllers, presets, scales; the demo song and all templates are played, live and exported |
| Plugins | VST3 scan, faulty files, playing, state with undo, save and reopen |
| Fuzz | thousands of random commands and damaged files: the project stays sound, undo is exact, the engine plays it. `SONARIUM_FUZZ="4000 100 8"` runs 4000 steps for 8 seeds from 100 |
| Vocals | words, lyrics files, notes, timing, cache, cancel, crash, lack of memory, a faulty graphics card, all with a made-up engine. With `SONARIUM_VOCALS` set to the folder of installed engines, Kokoro makes one real phrase; otherwise the test says that it was skipped |
| Ui | the real window with simulated mouse input: step grid, piano roll, playlist, mixer, **the whole workflow from loading to reopening**, layout, all themes; hundreds of random clicks, drags and keys in all panels. `SONARIUM_MONKEY="3000 100 3"` for longer runs: steps, first seed, seeds |

Tests keep their settings in a temporary folder and never open an audio device or a microphone.
The plugin tests need two small VST3 plugins, which take a few minutes to build once:
`cmake -S . -B build\release -DSONARIUM_TEST_PLUGINS=ON`. Without them, loading plugins is not tested, and the test says so.

**AddressSanitizer:** `scripts\build.ps1 -Config Asan -Target SonariumTests -Test`.

## Screenshots

```
SonariumTests.exe --screenshot out.png [--demo | file.sonarium] [--size 1536x820] [--dark] [--aero off] [--black]
                  [--show browser,rack,piano,playlist,mixer,vocals,settings,shortcuts,export,about,plugins,clip,slicer,looped,sends,markers,guide,playing,engines,rendering] [--edit reverb]
```

`!` after a panel name maximises it. `playing` lets the engine run for three seconds, so that meters move. `rendering` renders the vocals of the project for a while (with `SONARIUM_VOCALS`). `--edit` opens the editor of a channel (by name), an effect or a new instrument (by type).
`--write-icon file.png` draws the application icon.

## Speed

`SonariumTests.exe --speed` prints the processor share of each device and how long usual actions take in a very large
project (80 channels, 6000 clips). On the development PC an edit there takes under 1 ms and drawing the window 25 to 60 ms.

## The real program

```
Sonarium.exe --silent --demo --play --exit-after 30 --report report.txt
```

`--silent` mutes the output. The report holds the device, dropouts, CPU load and position. Set the
environment variable `SONARIUM_DATA` to a folder to keep a run away from your own settings.

## Vocal engines

`SonariumCli vocals status` shows what is installed and what the computer can do; `SonariumCli vocals bench` measures each engine on each backend with a short line.

## By hand

Automated tests cannot judge these:

1. Listen to the demo song, the four templates and each synth preset. Any clicks, harshness or wrong balance?
2. Play and edit for ten minutes. Do dragging, scrolling and snapping feel right?
3. Record a microphone and a MIDI keyboard. Does the take land on the beat?
4. Select an ASIO driver, if you have one.
5. Render vocals and listen: are the words clear, on the beat, and alive?
6. Scan and use your own VST3 plugins. Open their windows, save, reopen.
