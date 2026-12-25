#include "audio/OfflineRenderer.h"

namespace sonarium {

OfflineRenderer::OfflineRenderer(const Project& p, const RenderOptions& o, SampleLibrary& library, PluginProvider* plugins)
    : project(p), options(o) {
    for (const auto& sample : project.samples)
        samples[sample.path] = library.getNow(sample.path);
    engine = std::make_unique<Engine>([this](const juce::String& path) {
        const auto found = samples.find(path);
        return found != samples.end() ? found->second : SamplePtr();
    }, plugins);
    engine->setProject(project);
    PlaybackSettings playback;
    playback.songMode = options.songMode;
    playback.pattern = options.pattern;
    engine->setPlayback(playback);
    engine->prepare(options.sampleRate);
}

juce::Result OfflineRenderer::run(const Sink& master, const std::vector<TrackSink>& tracks, const std::function<bool(float)>& progress) {
    const auto* pattern = project.findPattern(options.pattern);
    const int end = options.songMode ? project.songLength() : pattern != nullptr ? pattern->lengthInTicks(project.beatsPerBar) : 0;
    if (end <= 0)
        return juce::Result::fail(options.songMode ? "The playlist is empty" : "There is no pattern to render");

    juce::AudioBuffer<float> block(2, maxBlockSize);
    const auto renderBlock = [&]() -> bool {
        engine->process(block.getArrayOfWritePointers(), 2, maxBlockSize);
        if (master != nullptr && ! master(block, maxBlockSize))
            return false;
        for (const auto& t : tracks)
            if (const auto* state = engine->trackState(t.track); state != nullptr && ! t.sink(state->buffer, maxBlockSize))
                return false;
        return true;
    };
    const auto writeError = juce::Result::fail("Could not write the audio file. Is the disk full?");

    engine->playOnceUntil(end);
    engine->seek(0);
    engine->play();
    while (engine->position() < end) {
        if (! renderBlock())
            return writeError;
        if (progress != nullptr && ! progress((float) std::min(1.0, engine->position() / end)))
            return juce::Result::fail("Cancelled");
    }
    engine->stop();

    // Continue until a third of a second stays below -72 dB.
    const int needed = (int) (options.sampleRate / 3.0);
    int quiet = 0;
    for (int tail = 0; tail < options.maxTailSeconds * options.sampleRate && quiet < needed; tail += maxBlockSize) {
        if (! renderBlock())
            return writeError;
        quiet = block.getMagnitude(0, maxBlockSize) < 0.00025f ? quiet + maxBlockSize : 0;
    }
    return juce::Result::ok();
}

juce::AudioBuffer<float> OfflineRenderer::renderToBuffer() {
    juce::AudioBuffer<float> result(2, 1 << 16);
    int length = 0;
    run([&](const juce::AudioBuffer<float>& block, int n) {
        if (length + n > result.getNumSamples())
            result.setSize(2, result.getNumSamples() * 2, true);
        for (int c = 0; c < 2; ++c)
            result.copyFrom(c, length, block, c, 0, n);
        length += n;
        return true;
    }, {}, nullptr);
    result.setSize(2, length, true);
    return result;
}

} // namespace sonarium
