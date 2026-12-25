#include "core/ProjectStore.h"

namespace sonarium {

constexpr size_t maxUndoSteps = 500;

void ProjectStore::replace(Project next, juce::int64 nextRevision) {
    const auto before = std::exchange(current, std::move(next));
    revision = nextRevision;
    listeners.call([&](Listener& l) { l.projectChanged(before, current); });
}

void ProjectStore::pushUndo(Step step) {
    undoStack.push_back(std::move(step));
    if (undoStack.size() > maxUndoSteps)
        undoStack.erase(undoStack.begin());
    redoStack.clear();
}

juce::Result ProjectStore::apply(const juce::String& label, const juce::String& mergeKey,
                                 const std::function<juce::Result(Project&)>& edit) {
    auto next = current;
    if (const auto result = edit(next); result.failed())
        return result;
    if (next == current)
        return juce::Result::ok();

    const bool merges = mergeKey.isNotEmpty() && mergeKey == lastMergeKey && ! undoStack.empty();
    if (! transaction && ! merges)
        pushUndo({ label, current, revision });
    lastMergeKey = mergeKey;
    replace(std::move(next), ++lastRevision);
    return juce::Result::ok();
}

void ProjectStore::beginTransaction(const juce::String& label) {
    jassert(! transaction);
    transaction = Step { label, current, revision };
    lastMergeKey.clear();
}

void ProjectStore::commitTransaction() {
    if (! transaction)
        return;
    auto step = std::move(*transaction);
    transaction.reset();
    lastMergeKey.clear();
    if (step.revision == revision)
        return;
    pushUndo(std::move(step));
    listeners.call([&](Listener& l) { l.projectChanged(current, current); }); // there is something to undo now
}

void ProjectStore::rollbackTransaction() {
    if (! transaction)
        return;
    auto step = std::move(*transaction);
    transaction.reset();
    lastMergeKey.clear();
    if (step.revision != revision)
        replace(std::move(step.project), step.revision);
}

bool ProjectStore::undo() {
    if (undoStack.empty() || transaction)
        return false;
    auto step = std::move(undoStack.back());
    undoStack.pop_back();
    redoStack.push_back({ step.label, current, revision });
    lastMergeKey.clear();
    // Identifiers stay unique even across undo.
    step.project.nextId = std::max(step.project.nextId, current.nextId);
    replace(std::move(step.project), step.revision);
    return true;
}

bool ProjectStore::redo() {
    if (redoStack.empty() || transaction)
        return false;
    auto step = std::move(redoStack.back());
    redoStack.pop_back();
    undoStack.push_back({ step.label, current, revision });
    lastMergeKey.clear();
    step.project.nextId = std::max(step.project.nextId, current.nextId);
    replace(std::move(step.project), step.revision);
    return true;
}

void ProjectStore::reset(Project replacement) {
    undoStack.clear();
    redoStack.clear();
    transaction.reset();
    lastMergeKey.clear();
    replace(std::move(replacement), ++lastRevision);
    savedRevision = revision;
}

} // namespace sonarium
