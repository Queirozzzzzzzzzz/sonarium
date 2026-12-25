#pragma once

#include "core/Model.h"

#include <juce_core/juce_core.h>

#include <optional>

namespace sonarium {

/** Keeps a copy of unsaved work, so that it survives a crash or power cut.

    Each running instance owns one file in %APPDATA%/Sonarium/Recovery and holds a system-wide lock
    named after it. A file whose lock is free was left behind by an instance that did not exit normally. */
class Recovery {
public:
    explicit Recovery(const juce::File& folder);

    struct Found {
        Project project;
        juce::File originalFile; // may not exist
        juce::Time savedAt;
        juce::File recoveryFile;
    };

    /** The most recent abandoned copy, if any. */
    std::optional<Found> find() const;
    /** Deletes abandoned copies. */
    void discardAbandoned();

    void store(const Project&, const juce::File& originalFile);
    /** Call after saving or on a normal exit. */
    void clear();

private:
    std::vector<juce::File> abandonedFiles() const;

    juce::File folder, own;
    std::unique_ptr<juce::InterProcessLock> lock;
};

} // namespace sonarium
