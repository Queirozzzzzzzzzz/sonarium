#include "audio/OfflineRenderer.h"

namespace sonarium {

OfflineRenderer::OfflineRenderer(const Project& p, const RenderOptions& o, SampleLibrary& library, PluginProvider* plugins)
    : project(p), options(o) {
    for (const auto& sample : project.samples)
        samples[{ sample.path, {} }] = library.getNow(sample.path);
    for (const auto& clip : *project.clips) // before the export moves to its own thread
        if (const auto* sample = clip.kind == ClipKind::audio ? project.findSample(clip.source) : nullptr)
            samples[{ sample->path, variantFor(project, clip) }] = library.getNow(sample->path, variantFor(project, clip));
    engine = std::make_unique<Engine>([this](const juce::String& path, const SampleVariant& variant) {
        const auto found = samples.find({ path, variant });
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
    const int start = options.songMode ? options.startTick : 0;
    const int end = options.songMode ? (options.endTick > 0 ? options.endTick : project.songLength()) : pattern != nullptr ? pattern->lengthInTicks(project.beatsPerBar) : 0;
    if (end <= start)
        return juce::Result::fail(options.songMode ? "The playlist is empty" : "There is no pattern to render");

    juce::AudioBuffer<float> block(2, maxBlockSize), rest(2, maxBlockSize);
    // Slow plugins make everything late; what comes before the first beat is left out.
    std::vector<int> skip;
    for (const auto& t : tracks)
        skip.push_back(engine->latencyOf(t.track));
    const int latency = engine->latencyOf(project.master().id);
    int skipMaster = latency;
    const auto deliver = [&](const juce::AudioBuffer<float>& audio, int& toSkip, const Sink& sink) {
        const int left = std::min(toSkip, maxBlockSize), count = maxBlockSize - left;
        toSkip -= left;
        if (left == 0)
            return sink(audio, maxBlockSize);
        for (int c = 0; c < 2 && count > 0; ++c)
            rest.copyFrom(c, 0, audio, c, left, count);
        return count == 0 || sink(rest, count);
    };
    const auto renderBlock = [&]() -> bool {
        engine->process(block.getArrayOfWritePointers(), 2, maxBlockSize);
        if (master != nullptr && ! deliver(block, skipMaster, master))
            return false;
        for (size_t i = 0; i < tracks.size(); ++i)
            if (const auto* state = engine->trackState(tracks[i].track); state != nullptr && ! deliver(state->buffer, skip[i], tracks[i].sink))
                return false;
        return true;
    };
    const auto writeError = juce::Result::fail("Could not write the audio file. Is the disk full?");

    engine->playOnceUntil(end);
    engine->seek(start);
    engine->play();
    while (engine->position() < end) {
        if (! renderBlock())
            return writeError;
        if (progress != nullptr && ! progress((float) std::clamp((engine->position() - start) / (end - start), 0.0, 1.0)))
            return juce::Result::fail("Cancelled");
    }
    engine->stop();

    // Continue until a third of a second stays below -72 dB.
    const int needed = (int) (options.sampleRate / 3.0) + latency;
    int quiet = 0;
    for (int tail = 0; tail < options.maxTailSeconds * options.sampleRate && quiet < needed; tail += maxBlockSize) {
        if (! renderBlock())
            return writeError;
        quiet = block.getMagnitude(0, maxBlockSize) < 0.00025f ? quiet + maxBlockSize : 0;
    }
    return juce::Result::ok();
}

float OfflineRenderer::takeReduction(Id device) {
    const auto* state = engine->effectState(device);
    auto* meter = state != nullptr && state->effect != nullptr ? state->effect->reductionMeter() : nullptr;
    return meter != nullptr ? meter->take() : 0.0f;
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
