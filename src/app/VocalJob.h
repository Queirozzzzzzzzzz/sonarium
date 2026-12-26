#pragma once

#include "commands/Commands.h"
#include "vocals/VocalRenderer.h"

namespace sonarium {

/** Renders phrases and puts each take into the project as soon as it is ready. Message thread only. */
class VocalJob {
public:
    using Run = std::function<CommandResult(const juce::String& name, const juce::var& args, const juce::String& mergeKey)>;

    /** `folder` receives the audio files. */
    VocalJob(const Project&, const std::vector<Id>& phrases, const VocalSettings&, const juce::File& folder, VocalRenderer::Runner = Generation::run, const Hardware& = Hardware::detect());

    /** Places what is finished. All of it is one undo step, unless the project was edited meanwhile. */
    juce::Result update(const Project&, const Run&);
    void cancel() { renderer.cancel(); }
    VocalRenderer::Status status() const { return renderer.status(); }
    /** Whether a phrase still waits for its take. */
    bool isWaiting(Id phrase) const { return waiting.contains(phrase); }

private:
    juce::File folder;
    juce::String mergeKey;
    std::set<Id> waiting;
    VocalRenderer renderer; // last, so that it ends first
};

/** The phrases of a project, or of one vocal track, that have no audio or audio made from something else. */
std::vector<Id> phrasesToRender(const Project&, Id vocal = 0);

} // namespace sonarium
