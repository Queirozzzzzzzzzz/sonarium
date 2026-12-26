# Architecture

```
interface (ui/, modules/)      scripts, AI agents (ai/, cli/)
            \                      /
             Session (app/)       /
               |  run("notes.add", …)
          CommandDispatcher (commands/)   validation, typed parameters
               |
          ProjectStore (core/)            undo, transactions
               |  projectChanged
          PlanBuilder (audio/)            project → RenderPlan, message thread
               |  atomic pointer
          Engine::process (audio/)        audio thread
```

| Folder | Contents | May depend on |
|---|---|---|
| `src/shared` | copy-on-write, small utilities | JUCE core |
| `src/core` | project model, store, device and parameter types | shared |
| `src/commands` | the command registry, by domain | core |
| `src/project` | JSON format, files, MIDI files, factory content, presets | core, commands |
| `src/vocals` | optional vocal engines: phonemes, timing, jobs in a second process, cache ([VOCALS.md](VOCALS.md)) | core, project |
| `src/audio` | engine, instruments, effects, plugins, recording, export | core |
| `src/ai` | command scripts, descriptions for agents, project reports | commands, project, audio |
| `src/app` | `Session`: everything behind the interface | all above |
| `src/ui` | themes, components, window layout | app |
| `src/modules` | one folder per panel | app, ui |
| `src/cli` | command-line tool | all but ui, modules |

CMake builds `sonarium_core` (no interface), `sonarium_ui`, and the programs `Sonarium`, `SonariumCli`
and `SonariumTests`.

## Project model

`Project` is a plain value: vectors of channels, patterns, tracks, mixer tracks, samples, automations and
clips. Large lists sit in `Cow<T>`, so copying a project is cheap and copies share what did not change.
Undo therefore keeps earlier projects instead of inverse operations. A failed edit is thrown away
with its copy.

- `ProjectStore::apply` runs an edit on a copy and commits it. Edits with the same `mergeKey` (one mouse
  drag) become a single undo step.
- `beginTransaction`, `commitTransaction`, `rollbackTransaction` group edits. Listeners see them
  immediately, which is how a proposal can be previewed and rejected.
- Ids are integers unique in the project and never reused. Time is in ticks: 960 per beat, 240 per
  step. Key 60 is C5.
- The step grid and the piano roll edit the same notes.

## Audio

`Engine` has three kinds of callers: the message thread (new plans, transport), the MIDI thread (live
notes) and the audio thread (`process`).

After each change `PlanBuilder` compiles a `RenderPlan`: sorted note events per pattern, clips, mixer
order, and one flat array with every automatable value. The audio thread swaps it in at the next block
and hands the old one back through a queue, so memory is freed on the message thread.
DSP state (voices, filter memory, plugins) belongs to shared state objects keyed by device id and
survives plan changes; it is dropped when another project opens.

- Blocks are split into at most 256 samples and at loop points. Events carry exact sample offsets.
- Sounding notes are tracked by the engine, not the plan, so editing while playing cannot leave notes hanging.
- Automation writes into the live copy of the value array once per chunk; gains are smoothed.
- A block with NaN or infinity, from a plugin or a damaged file, is cleared where it appears and the processor
  that made it is reset; otherwise filters and echoes would keep it for good. `invalidBlocks()` counts them; tests expect 0.
- `OfflineRenderer` uses a second engine with the same code, so an export sounds like playback.

**Plugins** (`audio/plugins`): `PluginHost` scans VST3 files in a second process (the program started
with `--scan-plugin`), and remembers files that crash or hang. Loaded plugins are kept per device id.
A change made in a plugin's window is captured as text and stored with `device.set`, which makes it
undoable and part of the project.

**Recording** (`Session`, `Recorder`, `ControlRecorder`): notes and audio are captured by the audio thread and
collected on the message thread. Knob movements are found by comparing versions of the project, so they are
recorded whoever moves the knob. While a control is recorded, older automation of it is ignored.

**Devices** (`AudioHost`): when an output disappears JUCE falls back to another; the host ends a running take, tells the
user, and returns to the chosen output once it is back. `MidiInputs` opens every MIDI input that is plugged in and was
not switched off. Tests use a made-up device type, so they never touch real devices.

**MIDI input** (`AudioHost`): notes go to the selected channel, and end on the channel they began on. The pedal
is handled before the engine. Controllers are queued for the message thread, where `Session` turns them into
ordinary commands through `Project::controllers`.

**Vocals** (`vocals`, `app/VocalJob`): phrases with syllables and notes are part of the project. `VocalRenderer` turns them into audio files in a second
process (the program started with `--generate`), as the plugin scan does; `VocalJob` places each with the command `vocal.setTake`. The engine only ever sees audio clips.

**Templates** (`app/Templates`): the demo song and the factory templates are command scripts in `assets/`,
written by `scripts/make_*.py`. The user's templates are project files.

## Interface

`Session` is the only object panels talk to. A `Panel` subscribes to it, reads the project and runs
commands; it never changes state directly. `Shell` is what panels may ask of the main window.
`MainComponent` implements menus and shortcuts, and `Workspace` holds the internal windows.
Drawing is event driven: only meters, playheads and moving parts repaint on the display clock.
See [DESIGN_SYSTEM.md](DESIGN_SYSTEM.md).

## Files

Projects are saved atomically (temporary file, then replace). `Recovery` writes a separate copy every
few minutes while there is unsaved work; a lock tells copies of running instances from abandoned ones.
Samples are referenced relative to the project, by `factory:` name or by absolute path, and searched in
the sample folders when missing.
