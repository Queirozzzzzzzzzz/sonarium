# Decisions

| Decision | Why | Consequence |
|---|---|---|
| JUCE 9.0.7, pinned by commit | Audio devices, VST3, DSP and interface in one library | Must be AGPLv3 or use a JUCE licence |
| AGPLv3 | Satisfies JUCE and the ASIO SDK; allows free distribution | Closed source later needs the JUCE licence, and the Steinberg agreement or no ASIO |
| C++20, one executable, static runtime | Nothing to install | 11 MB program |
| Copy-on-write project, undo by snapshots | Undo, rollback and preview are the same mechanism; cannot get out of step | Slightly more memory per step |
| One command registry for interface, scripts and AI | Same validation and undo for everybody | Each feature starts with a command |
| Immutable render plan, swapped atomically | No locks on the audio thread | Every edit recompiles; sequences are cached |
| 960 ticks per beat, integers | Exact grid positions, including triplets | Tempo changes only affect the conversion |
| JSON project format | Readable by people and agents; diffs well | Larger than binary; note data is compact enough |
| Internal windows instead of native ones | FL-like workspace, Aero glass, one theme | Plugins still open native windows |
| Glass is a blurred copy of the backdrop, made once per resize | Aero look without cost per frame | Glass shows the scenery, not the windows behind it |
| Plugins scanned in a second process | A faulty plugin cannot take the program down | Loaded plugins still run inside the program |
| MP3 through Windows Media Foundation | No extra library | Constant 320 kbit/s |
| Patch to JUCE's WASAPI device query (`cmake/Juce.cmake`) | It asked the driver about 64 channels at every rate, which took 7 s here. The driver still needs 1 s to start, so the window is drawn first | Checked at configure time; warns if JUCE changes |
| Patch to JUCE's Direct2D: no multithreaded optimization | It woke a dozen threads for every small shape. The program used 2.4 processor cores while playing the demo song, now 0.55 | Same check. Drawing a full window at once uses one core only |
| Knob recording compares project versions instead of watching controls | One mechanism for mouse, MIDI devices and scripts | Plugin windows are not recorded |
| MIDI controllers are linked in the project, not in the settings | A link names a device in the song; undo applies | Links are made again for each song, or kept in a template |
| Demo and templates are command scripts | They test the same interface that agents use | Changes to commands must keep them valid; a test plays each one |
| Plugin and audio device errors are messages, never dialogs that block | Work continues | Shown in the hint area for a few seconds |
