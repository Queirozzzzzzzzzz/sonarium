# Sonarium

Offline Windows DAW in C++20 with JUCE 9. FL Studio-like workflow, original Frutiger Aero design.
Start with `docs/PROGRESS.md` (state, next steps) and `docs/ARCHITECTURE.md`.
To write or edit songs, `docs/AI_COMPOSITION.md` is enough; no source code needed.

## Commands

```powershell
scripts\build.ps1                          # Release build in build\release
scripts\build.ps1 -Test                    # build and run all tests
scripts\build.ps1 -Target SonariumTests    # one target
build\release\SonariumTests_artefacts\Release\SonariumTests.exe Engine Ui    # some categories
build\release\SonariumTests_artefacts\Release\SonariumTests.exe --screenshot out.png --demo --dark --show mixer!
```

Run `cmake` again (or touch `CMakeLists.txt`) after adding a source file. `docs/TESTING.md` has the rest.
"Permission denied" when starting a fresh build is Windows Smart App Control, not a bug: see PROGRESS.

## Rules

- **Every change to a project goes through a command** (`Session::run`), so that the interface, scripts
  and AI agents share validation and undo. New feature: command first, then test, then interface.
- **The audio thread never locks, allocates or does I/O.** `Engine::process` and everything it calls. The
  Realtime test fails on any allocation.
- **Every visible control works.** No placeholders, no disabled "coming soon" items.
- `src/` outside `modules/` and `ui/` must not include interface code.
- Colours, fonts and gradients come from `Theme`; standard controls are drawn by `AeroLookAndFeel`. Check
  light, dark, Aero, standard and black with screenshots.
- No modal loops: dialogs, menus and file choosers are asynchronous. Guard callbacks with `SafePointer`.
- Ids in project files are never reused; command and shortcut ids are never renamed or renumbered.
- A change to the project format needs a new version, a migration and a test, unless it only adds an optional
  field whose absence keeps the old meaning (`docs/PROJECT_FORMAT.md`).
- Only original sounds and artwork. No accounts, telemetry or network access.
- Match the style around you: `/W4` clean, short comments that say why, simple English in the interface.
- Update `docs/FEATURES.md` and `docs/PROGRESS.md` with every milestone. Do not push without being asked.
