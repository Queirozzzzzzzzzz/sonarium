#pragma once

#include "audio/RenderPlan.h"
#include "audio/SampleLibrary.h"
#include "audio/Timeline.h"

namespace sonarium {

/** A single-producer, single-consumer queue that never blocks or allocates. */
template <typename T, int capacity>
class RealtimeQueue {
public:
    bool push(const T& item) noexcept {
        const auto scope = fifo.write(1);
        if (scope.blockSize1 + scope.blockSize2 < 1)
            return false;
        items[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = item;
        return true;
    }
    bool pop(T& item) noexcept {
        const auto scope = fifo.read(1);
        if (scope.blockSize1 + scope.blockSize2 < 1)
            return false;
        item = items[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
        return true;
    }

private:
    juce::AbstractFifo fifo { capacity };
    std::array<T, (size_t) capacity> items {};
};

/** A note played by hand. */
struct LiveNote { Id channel = 0; int key = 0; float velocity = 0.0f; bool on = false; };
/** A live note with the position at which it was heard, for recording. */
struct RecordedNote { LiveNote note; double tick = 0.0; };

/** Turns a project into sound.

    The message thread compiles a RenderPlan after each change and passes it over through an atomic
    pointer. The audio thread swaps it in at the start of a block and passes the old one back, to be
    deleted on the message thread. Nothing in `process` locks, allocates or does I/O. */
class Engine {
public:
    explicit Engine(PlanBuilder::SampleSource, PluginProvider* = nullptr);
    ~Engine();

    // ---- Message thread ----
    /** Sets the sample rate and rebuilds all DSP. `process` must not run meanwhile. */
    void prepare(double sampleRate);
    double sampleRate() const { return rate; }

    void setProject(const Project&);
    void setPlayback(const PlaybackSettings&);
    const PlaybackSettings& playback() const { return settings; }
    /** Compiles the project again, for example after a sample finished loading. */
    void refresh();
    /** Starts all instruments and effects afresh with the next project. */
    void forgetProcessors() { builder.prepare(rate); }
    /** Deletes plans that the audio thread no longer uses. Call regularly. */
    void collectGarbage();

    /** Starts playing, after clicking the given number of beats. */
    void play(int beatsToCount = 0) { countIn = beatsToCount; playRequested = true; }
    void stop() { playRequested = false; }
    bool isPlaying() const { return playRequested; }
    void seek(int tick) { seekRequested = tick; reportedPosition = tick; }
    /** In ticks, for display. */
    double position() const { return reportedPosition; }
    double currentTempo() const { return reportedTempo; }
    /** How often a block had to be silenced because it held NaN or infinity. */
    int invalidBlocks() const { return faults; }
    /** Silences everything, including reverb tails. */
    void panic() { panicRequested = true; }
    /** For rendering: plays once and starts no notes at or after `tick`. */
    void playOnceUntil(int tick) { looping = false; endTick = tick; }

    void playNote(const LiveNote& note) { uiNotes.push(note); }
    ChannelState* channelState(Id id) const { return builder.channelState(id); }
    TrackState* trackState(Id id) const { return builder.trackState(id); }
    EffectState* effectState(Id device) const { return builder.effectState(device); }
    /** Samples by which a mixer track is heard late because of its plugins. Paths are kept together. */
    int latencyOf(Id track) const { return builder.latencyOf(track); }

    /** Notes played while the transport ran, in order. */
    bool nextRecordedNote(RecordedNote& note) { return recordedNotes.pop(note); }

    // ---- MIDI thread ----
    void playMidiNote(const LiveNote& note) { midiNotes.push(note); }
    /** The channel that MIDI keyboards play. */
    std::atomic<Id> midiChannel { 0 };
    /** Their pitch wheel, in semitones. */
    std::atomic<float> midiBend { 0.0f };

    // ---- Audio thread ----
    /** Where in the next block the song starts to move: 0 while it plays, `numSamples` while it does
        not. Call before `process`. */
    int rollingFrom(int numSamples) const noexcept {
        return playing && playRequested ? 0 : ! playRequested || (countLeft == 0 && countIn > 0) ? numSamples : std::min(countLeft, numSamples);
    }
    /** Fills `numChannels` outputs. */
    void process(float* const* outputs, int numChannels, int numSamples) noexcept;

private:
    struct ActiveNote { Id channel = 0; int key = 0, tag = 0; juce::int64 samplesLeft = 0; bool used = false; };
    struct ChannelEvent { int channel; NoteEvent event; int order; }; // `order` decides between events on the same sample
    struct ClipVoice { Id clip = 0; double position = 0.0; int start = 0; double offset = 0.0; const SampleData* sample = nullptr; bool used = false, touched = false; };

    void publish(std::unique_ptr<RenderPlan>);
    void adoptPlan() noexcept;
    void updateTransport() noexcept;
    int samplesPerBeat() const noexcept;
    void processChunk(int numSamples) noexcept;
    void applyAutomation(double tick) noexcept;
    void gatherLiveNotes(int numSamples) noexcept;
    void gatherSequence(juce::Range<int> ticks, int numSamples) noexcept;
    void gatherPattern(const RenderPlan::PatternNode&, juce::Range<int> ticks, int clipStart, int clipEnd, int offset, int numSamples) noexcept;
    void advanceActiveNotes(int numSamples) noexcept;
    void releaseActiveNotes() noexcept;
    void addEvent(int channel, NoteEvent) noexcept;
    int offsetOf(int tick, int numSamples) const noexcept;
    void renderChannels(int numSamples) noexcept;
    void applyPluginParams(ExternalParameters&, const std::vector<RenderPlan::PluginParam>&) const noexcept;
    void renderAudioClips(double tick, int numSamples) noexcept;
    void renderMixer(int numSamples) noexcept;
    /** Faulty plugins and files can produce NaN or infinity, which filters and echoes would keep for
        good. Clears such a block and returns true. */
    bool removeInvalid(juce::AudioBuffer<float>&, int numSamples) noexcept;
    void renderPreview(int numSamples) noexcept;
    void renderClick(int numSamples) noexcept;
    ProcessContext contextFor(RenderPlan::Params, const SampleData*) const noexcept;
    static void addWithGain(juce::AudioBuffer<float>& target, const juce::AudioBuffer<float>& source, int numSamples,
                            StereoGain&, float volume, float pan, bool audible) noexcept;

    // Message thread
    PlanBuilder builder;
    PlanBuilder::SampleSource sampleSource;
    PluginProvider* plugins;
    Project project;
    PlaybackSettings settings;
    double rate = 44100.0;

    // Shared
    std::atomic<RenderPlan*> pendingPlan { nullptr };
    RealtimeQueue<RenderPlan*, 64> retiredPlans;
    RealtimeQueue<LiveNote, 512> uiNotes, midiNotes;
    RealtimeQueue<RecordedNote, 1024> recordedNotes;
    std::atomic<bool> playRequested { false }, panicRequested { false }, looping { true };
    std::atomic<int> countIn { 0 }, seekRequested { -1 }, endTick { std::numeric_limits<int>::max() };
    std::atomic<double> reportedPosition { 0.0 }, reportedTempo { 120.0 };
    std::atomic<int> faults { 0 };

    // Audio thread
    RenderPlan* plan = nullptr;
    Timeline timeline;
    bool playing = false;
    int countLeft = 0, countToClick = 0, countedBeats = 0; // samples, samples, beats
    std::array<ActiveNote, 512> activeNotes;
    // Never resized, so nothing is allocated while playing
    std::vector<ChannelEvent> events = std::vector<ChannelEvent>(2048);  // of all channels in this block
    std::vector<NoteEvent> channelEvents = std::vector<NoteEvent>(2048); // of the channel being rendered
    std::array<Id, 128> midiKeys {};             // the channel that each key of a MIDI keyboard plays
    int numEvents = 0, nextTag = 1;
    std::array<ClipVoice, 128> clipVoices;
    juce::AudioBuffer<float> scratch { 2, maxBlockSize }, sidechain { 2, maxBlockSize }, mixed { 2, maxBlockSize };
    double previewPosition = -1.0;
    int previewSerial = 0;
    int clickSample = -1, clickOffset = 0;
    bool clickAccent = false;
};

} // namespace sonarium
