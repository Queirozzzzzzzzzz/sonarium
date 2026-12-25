#pragma once

#include "core/Model.h"

#include <functional>
#include <optional>

namespace sonarium {

/** Owns the current project and its history.

    Every edit runs on a copy that replaces the project only when it succeeds, so a failed edit
    changes nothing. Undo keeps earlier copies; unchanged parts are shared between them.
    Message thread only. */
class ProjectStore {
public:
    struct Listener {
        virtual ~Listener() = default;
        virtual void projectChanged(const Project& before, const Project& now) = 0;
    };

    ProjectStore() : current(createDefaultProject()) {}

    const Project& project() const { return current; }

    /** Runs `edit` on a copy and commits it if it returns ok. Edits that share a non-empty
        `mergeKey` with the previous one (such as one fader drag) become a single undo step. */
    juce::Result apply(const juce::String& label, const juce::String& mergeKey,
                       const std::function<juce::Result(Project&)>& edit);

    /** Groups all edits up to commit() into one undo step; rollback() discards them. While open,
        listeners see the edits, which is how a proposed change can be previewed. */
    void beginTransaction(const juce::String& label);
    void commitTransaction();
    void rollbackTransaction();
    bool inTransaction() const { return transaction.has_value(); }

    bool undo();
    bool redo();
    juce::String undoLabel() const { return undoStack.empty() ? juce::String() : undoStack.back().label; }
    juce::String redoLabel() const { return redoStack.empty() ? juce::String() : redoStack.back().label; }

    /** The latest steps that can be undone or redone, the next one first. */
    juce::StringArray undoLabels(int most) const { return labelsOf(undoStack, most); }
    juce::StringArray redoLabels(int most) const { return labelsOf(redoStack, most); }

    /** Replaces the project and clears the history (new, open). */
    void reset(Project replacement);

    bool isModified() const { return revision != savedRevision; }
    void markSaved() { savedRevision = revision; lastMergeKey.clear(); }
    /** Marks a restored project as having unsaved work. */
    void markModified() { savedRevision = -1; }
    juce::int64 currentRevision() const { return revision; }

    void addListener(Listener* l) { listeners.add(l); }
    void removeListener(Listener* l) { listeners.remove(l); }

private:
    struct Step { juce::String label; Project project; juce::int64 revision; };

    static juce::StringArray labelsOf(const std::vector<Step>& stack, int most) {
        juce::StringArray result;
        for (auto step = stack.rbegin(); step != stack.rend() && result.size() < most; ++step)
            result.add(step->label);
        return result;
    }
    void replace(Project next, juce::int64 nextRevision);
    void pushUndo(Step step);

    Project current;
    std::vector<Step> undoStack, redoStack;
    std::optional<Step> transaction;
    juce::String lastMergeKey;
    juce::int64 revision = 0, savedRevision = 0, lastRevision = 0;
    juce::ListenerList<Listener> listeners;
};

} // namespace sonarium
