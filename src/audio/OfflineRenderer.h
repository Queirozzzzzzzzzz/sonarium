#pragma once

#include "audio/Engine.h"

namespace sonarium {

struct RenderOptions {
    double sampleRate = 44100.0;
    bool songMode = true;
    Id pattern = 0;              // when not in song mode
    int startTick = 0, endTick = 0; // song mode: the part to render; without an end, the whole song
    double maxTailSeconds = 8.0; // time for reverb and releases to fade out
};

/** Renders faster than real time with its own engine, so playback is not disturbed. */
class OfflineRenderer {
public:
    /** Receives consecutive blocks of the master, or of each mixer track for stems. Returns false to stop. */
    using Sink = std::function<bool(const juce::AudioBuffer<float>&, int numSamples)>;
    struct TrackSink { Id track; Sink sink; };

    /** Loads what the project needs. Message thread. */
    OfflineRenderer(const Project&, const RenderOptions&, SampleLibrary&, PluginProvider* = nullptr);

    /** Runs on any thread. `progress` receives 0..1 and returns false to cancel. */
    juce::Result run(const Sink& master, const std::vector<TrackSink>& tracks, const std::function<bool(float)>& progress);

    /** For tests and analysis. */
    juce::AudioBuffer<float> renderToBuffer();
    int invalidBlocks() const { return engine->invalidBlocks(); }
    /** The most a compressor or limiter has turned down since the last call, in dB. Call from `progress`. */
    float takeReduction(Id device);

private:
    Project project;
    RenderOptions options;
    std::map<SampleLibrary::VariantKey, SamplePtr> samples;
    std::unique_ptr<Engine> engine;
};

} // namespace sonarium
