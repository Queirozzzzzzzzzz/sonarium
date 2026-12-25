# Roadmap

In order of value for the person making music. [FEATURES.md](FEATURES.md) has the present state.

## Next: make it trustworthy

1. **Listen and play.** Work through the checklist in [PROGRESS.md](PROGRESS.md) with ears and hands: factory sounds, real recording, a MIDI
   keyboard, ASIO, some commercial VST3 plugins. Fix what turns up before adding anything.
2. **Code signing and an installer** with file association. Without a signature, Smart App Control may block a release.
3. **Plugins in their own process**, so that a crash costs one plugin and not the session.

## Then: sound and speed

4. Parallel mixing over independent tracks.
5. Streaming long audio files from disk.
6. Better stretching of full mixes; tempo automation that reaches stretched clips.
7. Track groups.
8. A multi-sample instrument, more presets and factory sounds; pitch bends stored in patterns.
9. Time signature changes, clip groups.
10. Detachable windows for several monitors; accessibility of the grids.

## AI

The foundation (commands, schemas, transactions, preview, command-line tool) is ready. The steps are
described in [AI_INTEGRATION.md](AI_INTEGRATION.md):

1. An MCP server around the command registry, so that existing agents can edit projects.
2. A panel that shows a proposed change, plays it and accepts or rejects it.
3. Local models for tagging sounds and separating stems, as background jobs.
4. Optional cloud providers: off by default, explicit consent, never needed for anything else.
5. Offline singing or speech for the vocal guide. The notes, syllables and times are there (`examples/pharaohs-legacy/lyrics.py`); what is missing is a
   voice whose licence fits the AGPLv3 and which is small enough to ship or to install separately. It should end in ordinary commands (`sample.add`, `clips.add`).

## Working on this with Claude Code

Start a **fresh session per item**, and point it to `docs/PROGRESS.md` and the item above.

| Work | Model | Effort | Mode |
|---|---|---|---|
| Engine, threading, plugin process, stretching | Opus 5.6 | high | plan first, then auto |
| New commands, panels, effects following existing patterns | Sonnet 5.6 | medium | auto |
| Presets, texts, documentation, small fixes | Haiku 5.5 or Sonnet 5.6 | low | auto |
| Review before a release | Opus 5.6 | high | plan (read only), new session without the author's context |
| Installer, signing, anything that publishes | Opus 5.6 | medium | ask before each command |
