# AI integration

Two things exist: a documented command interface, with which an agent can build and edit whole projects with the same rules and undo as the
interface, and optional offline vocal engines ([VOCALS.md](VOCALS.md)). There is no chat or composing AI inside Sonarium.
**To compose or edit songs, read [AI_COMPOSITION.md](AI_COMPOSITION.md)**; this page is about how it is built and what comes next.

## Available now

| Need | How |
|---|---|
| Know what can be done | `SonariumCli describe --brief`; without `--brief`, every command with a JSON Schema and every device with its parameters and ranges |
| Read a project | `SonariumCli inspect song.sonarium` (`--summary`, `--pattern`), or `ProjectSerializer::toVar` inside the program |
| Change a project | `SonariumCli run script.json --project in.sonarium --save out.sonarium` |
| Hear it | `SonariumCli render song.sonarium out.wav` |
| Make vocals | `SonariumCli vocals render song.sonarium --save song.sonarium` |
| Judge it without ears | `SonariumCli check song.sonarium`, or `ProjectReport::check` |
| Apply inside the program | `Session::runScript(script, "label")`: all or nothing, one undo step |
| Propose first | `beginTransaction`, run, let the user look and listen, then `commitTransaction` or `rollbackTransaction` |

A script is a list of commands. `as` names a result, `$name` uses it. This is the long form with single notes; the short
form and the notation for melodies and rhythms are in [AI_COMPOSITION.md](AI_COMPOSITION.md):

```json
[
  { "command": "channel.add", "args": { "instrument": "synth", "name": "Lead" }, "as": "lead" },
  { "command": "notes.add", "args": { "pattern": "$pattern", "channel": "$lead",
      "notes": [ { "start": 0, "length": 480, "key": 72 }, { "start": 480, "length": 480, "key": 76 } ] } },
  { "command": "clips.add", "args": { "clips": [ { "kind": "pattern", "source": "$pattern", "track": "$track1", "start": 0, "length": 15360 } ] } }
]
```

`$master`, `$pattern`, `$track1`, `$track2`… exist from the start. An error names the command and the argument, so
an agent can correct itself. `assets/demo/demo-song.json` and `assets/templates/` are complete songs written this way.

## Plan

1. **Agent panel.** A chat panel that sends the description of the commands and the project, receives a script,
   previews it in a transaction, and offers Keep and Discard. All model access behind one interface:

   ```cpp
   struct AiProvider {
       virtual juce::String name() const = 0;
       virtual bool needsNetwork() const = 0;
       /** Runs in the background; reports text as it arrives; can be cancelled. */
       virtual void complete(const AiRequest&, std::function<void(AiEvent)>) = 0;
   };
   ```
2. **Providers**, all optional and off by default: a local model (llama.cpp or Ollama), and cloud APIs with the user's
   own key, stored in the Windows credential store. Sonarium must stay complete without any of them, and
   must say clearly when something would leave the computer.
3. **MCP server** over the same registry (`describe`, `run`, `inspect`, `render`), so that external agents can work on
   a project.
4. **Audio models** (stem separation, transcription, generation) as background jobs that end in ordinary commands
   (`sample.add`, `notes.add`), with progress and cancel. Vocals work this way; `src/vocals/Generation` can run other models of audio.cpp.

Rules for all of it: agents only use commands; every change is one named undo step; nothing is applied without
the user seeing it; no project data is sent anywhere without consent.
