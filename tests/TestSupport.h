#pragma once

#include "commands/Commands.h"
#include "project/ProjectSerializer.h"

namespace sonarium::test {

/** A store with a dispatcher and shorthand for running commands that must succeed. */
struct Session {
    ProjectStore store;
    CommandDispatcher dispatcher { store };

    const Project& project() const { return store.project(); }
    CommandResult run(const juce::String& name, const juce::var& args, const juce::String& mergeKey = {}) {
        return dispatcher.run(name, args, mergeKey);
    }
    Id channel(int index) const { return project().channels[(size_t) index].id; }
    Id pattern(int index = 0) const { return project().patterns[(size_t) index].id; }
    Id track(int index = 0) const { return project().tracks[(size_t) index].id; }

    CommandResult addNote(Id patternId, Id channelId, int start, int key = 60, int length = ticksPerStep, float velocity = 0.8f) {
        return run("notes.add", makeArgs({ { "pattern", patternId }, { "channel", channelId },
            { "notes", juce::Array<juce::var> { makeArgs({ { "start", start }, { "key", key }, { "length", length }, { "velocity", velocity } }) } } }));
    }
    CommandResult addClip(const char* kind, Id source, Id trackId, int start, int length) {
        return run("clips.add", makeArgs({ { "clips", juce::Array<juce::var> {
            makeArgs({ { "kind", kind }, { "source", source }, { "track", trackId }, { "start", start }, { "length", length } }) } } }));
    }
};

/** Uses the vocal engines in the folder that SONARIUM_VOCALS names, while it exists. Never delete anything meanwhile. */
struct InstalledEngines {
    static inline juce::String folder; // as it was when the program started
    InstalledEngines() { _wputenv_s(L"SONARIUM_VOCALS", folder.toWideCharPointer()); }
    ~InstalledEngines() { _wputenv_s(L"SONARIUM_VOCALS", L""); }
};

/** A folder that is deleted at the end of the test. */
struct TemporaryFolder {
    juce::File folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("SonariumTests-" + juce::Uuid().toString());
    TemporaryFolder() { folder.createDirectory(); }
    ~TemporaryFolder() { folder.deleteRecursively(); }
    juce::File file(const juce::String& name) const { return folder.getChildFile(name); }
};

/** Lets timers and asynchronous updates run. */
void runMessages(int milliseconds);

} // namespace sonarium::test
