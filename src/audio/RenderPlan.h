#pragma once

#include "audio/Processors.h"
#include "audio/TimeStretch.h"
#include "core/Model.h"

#include <atomic>
#include <functional>

namespace sonarium {

/** The highest level since the display last asked. Written by the audio thread. */
class PeakMeter {
public:
    void add(float peak) noexcept {
        if (peak > value.load(std::memory_order_relaxed))
            value.store(peak, std::memory_order_relaxed);
    }
    float take() noexcept { return value.exchange(0.0f, std::memory_order_relaxed); }

private:
    std::atomic<float> value { 0.0f };
};

// DSP state that outlives a single plan. Touched only by the audio thread, except for the meters.
struct StereoGain { float left = 0.0f, right = 0.0f; bool started = false; };
struct ChannelState {
    std::unique_ptr<Instrument> instrument;
    StereoGain gain;
    PeakMeter meter;
};
/** Holds sound back by a fixed time, so that paths with slower processors stay together. */
struct DelayLine {
    explicit DelayLine(int samples) : ring(2, samples) { ring.clear(); }
    void process(juce::AudioBuffer<float>& audio, int numSamples) noexcept {
        for (int i = 0; i < numSamples; ++i) {
            for (int c = 0; c < 2; ++c)
                std::swap(ring.getWritePointer(c)[position], audio.getWritePointer(c)[i]);
            position = position + 1 < ring.getNumSamples() ? position + 1 : 0;
        }
    }
    juce::AudioBuffer<float> ring;
    int position = 0;
};
using DelayPtr = std::shared_ptr<DelayLine>; // nullptr when nothing has to wait

struct EffectState { std::unique_ptr<Effect> effect; };
struct TrackState {
    TrackState() : buffer(2, maxBlockSize) { buffer.clear(); }
    juce::AudioBuffer<float> buffer; // after a block: the track's output, behind its fader
    StereoGain gain;
    PeakMeter left, right;
    float shownLeft = 0.0f, shownRight = 0.0f; // message thread: the latest reading, for a second meter
};

/** A project compiled for the audio thread.

    Built on the message thread and never changed afterwards, except for `live`, which is scratch
    space for the audio thread. Every automatable value has a slot in one flat array. */
struct RenderPlan {
    struct Params { int first = 0, count = 0; };
    struct PluginParam { int slot, index; };
    static constexpr float notAutomated = -1.0f; // the value of a plugin parameter where no clip plays
    struct ChannelNode {
        Id id;
        std::shared_ptr<ChannelState> state;
        int volumeSlot; // panning follows
        Params params;
        bool audible;
        int track;
        SamplePtr sample;
        DelayPtr delay;
        std::vector<PluginParam> pluginParams;
    };
    struct SendNode { int target; float amount; std::shared_ptr<float> lastAmount; DelayPtr delay; };
    struct EffectNode { std::shared_ptr<EffectState> state; Params params; bool enabled; std::vector<PluginParam> pluginParams; Id id; int sidechain = -1; DelayPtr sidechainDelay; };
    struct TrackNode {
        Id id;
        std::shared_ptr<TrackState> state;
        int volumeSlot;
        bool audible;
        int output; // index in `tracks`; -1 for the master
        std::vector<EffectNode> effects;
        std::vector<SendNode> sends;
        DelayPtr outputDelay, clipDelay;
    };
    struct Event { int tick, length, key; float velocity; };
    using Sequence = std::vector<Event>;
    struct Part { int channel; std::shared_ptr<const Sequence> events; };
    struct PatternNode { int length = 0; std::vector<Part> parts; };
    struct PatternClip { int start, end, offset, pattern; };
    struct AudioClip { Id id; int start, end; double offset; float gain; int track, fadeIn, fadeOut; SamplePtr sample; };
    struct AutomationClip { int start, end, offset; Automation curve; };
    struct AutomationLane { int slot; const ParamSpec* spec; std::vector<AutomationClip> clips; };

    std::vector<ChannelNode> channels;
    std::vector<TrackNode> tracks; // sources before their outputs, so the master is last
    std::vector<PatternNode> patterns;
    std::vector<PatternClip> patternClips;
    std::vector<AudioClip> audioClips;
    std::vector<AutomationLane> automation;

    static constexpr int tempoSlot = 0;
    std::vector<float> base;
    mutable std::vector<float> live;

    bool songMode = false, metronome = false;
    int pattern = 0;                 // played in pattern mode
    int loopStart = 0, loopEnd = 0;  // the region that repeats
    int beatsPerBar = 4;
    int latency = 0; // samples from an event to the output

    SamplePtr preview;
    int previewSerial = 0; // a new number starts the preview

    int channelIndex(Id id) const {
        for (size_t i = 0; i < channels.size(); ++i)
            if (channels[i].id == id)
                return (int) i;
        return -1;
    }
};

/** What to play, decided by the user interface rather than the project. */
struct PlaybackSettings {
    bool songMode = false, metronome = false;
    Id pattern = 0;
    SamplePtr preview;
    int previewSerial = 0;
};

/** Creates processors for hosted plugins; returns nullptr if the plugin is unavailable. */
struct PluginProvider {
    virtual ~PluginProvider() = default;
    virtual std::unique_ptr<Instrument> createPluginInstrument(const Device&, double sampleRate) = 0;
    virtual std::unique_ptr<Effect> createPluginEffect(const Device&, double sampleRate) = 0;
};

/** The version of its file that an audio clip plays. */
SampleVariant variantFor(const Project&, const Clip&);

/** Compiles plans and keeps the DSP state of channels and tracks alive between them. */
class PlanBuilder {
public:
    using SampleSource = std::function<SamplePtr(const juce::String& path, const SampleVariant&)>;

    /** Drops all DSP state; plans in use keep theirs until they are deleted. */
    void prepare(double newSampleRate);

    std::unique_ptr<RenderPlan> build(const Project&, const PlaybackSettings&, const SampleSource&, PluginProvider*);

    ChannelState* channelState(Id) const;
    TrackState* trackState(Id) const;
    /** Samples by which a mixer track's output is late in the latest plan. */
    int latencyOf(Id track) const { const auto found = latencies.find(track); return found != latencies.end() ? found->second : 0; }

private:
    struct CachedSequence { Cow<NoteList> source; float swing; std::shared_ptr<const RenderPlan::Sequence> events; };

    std::shared_ptr<const RenderPlan::Sequence> sequenceFor(const Cow<NoteList>&, float swing);
    static std::vector<int> processingOrder(const Project&);
    void compensateLatency(RenderPlan&);
    DelayPtr delayFor(Id from, Id to, int samples);

    double sampleRate = 44100.0;
    std::map<Id, std::shared_ptr<ChannelState>> channelStates; // by device id: replacing the instrument starts afresh
    std::map<Id, std::shared_ptr<EffectState>> effectStates;
    std::map<Id, std::shared_ptr<TrackState>> trackStates;
    std::map<Id, Id> deviceOfChannel;
    std::map<std::pair<Id, Id>, std::shared_ptr<float>> sendAmounts;
    std::map<std::pair<Id, Id>, DelayPtr> delays, usedDelays;
    std::map<Id, int> latencies;
    std::map<const void*, CachedSequence> sequences, usedSequences;
};

} // namespace sonarium
