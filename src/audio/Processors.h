#pragma once

#include "audio/SampleData.h"
#include "core/DeviceTypes.h"

#include <array>
#include <atomic>
#include <memory>
#include <span>

namespace sonarium {

/** The engine never processes more samples than this at once. */
constexpr int maxBlockSize = 256;

/** A note starting or ending inside a block. `tag` pairs the end with its start. */
struct NoteEvent {
    int offset = 0;
    bool on = false;
    int key = 60;
    float velocity = 0.0f;
    int tag = 0;
    bool cut = false; // ends all notes at once, with a short fade
};

/** What a processor needs besides its audio. Everything stays valid during the call. */
struct ProcessContext {
    std::span<const float> params;    // in DeviceType order, automation applied
    const SampleData* sample = nullptr;
    double bpm = 120.0;
    double songTicks = 0.0;
    bool playing = false;
    float pitch = 0.0f; // semitones to add to all notes
    const juce::AudioBuffer<float>* sidechain = nullptr; // another track to listen to
};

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

/** The latest output of an effect, for a spectrum display. The audio thread only fills it while an
    editor watches. A reading may mix two blocks, which a display does not mind. */
class SpectrumTap {
public:
    static constexpr int size = 4096;
    std::atomic<bool> watched { false };
    void add(const juce::AudioBuffer<float>& audio, int numSamples) noexcept {
        int at = next.load(std::memory_order_relaxed);
        const float *left = audio.getReadPointer(0), *right = audio.getReadPointer(1);
        for (int i = 0; i < numSamples; ++i, at = (at + 1) % size)
            ring[(size_t) at].store(0.5f * (left[i] + right[i]), std::memory_order_relaxed);
        next.store(at, std::memory_order_release);
    }
    /** Copies the last `size` samples, oldest first. */
    void read(float* target) const noexcept {
        const int from = next.load(std::memory_order_acquire);
        for (int i = 0; i < size; ++i)
            target[i] = ring[(size_t) ((from + i) % size)].load(std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<float>, (size_t) size> ring {};
    std::atomic<int> next { 0 };
};

/** Whether every sample is a real number. Peak functions cannot tell, as they may skip NaN. */
inline bool isFinite(const juce::AudioBuffer<float>& audio, int numSamples) noexcept {
    float sum = 0.0f;
    for (int c = 0; c < audio.getNumChannels(); ++c)
        for (int i = 0; i < numSamples; ++i)
            sum += audio.getReadPointer(c)[i] * 0.0f; // NaN for NaN and infinity
    return sum == 0.0f;
}

/** Parameters that are not in the device tables, which means those of hosted plugins. */
class ExternalParameters {
public:
    virtual ~ExternalParameters() = default;
    /** The position of a parameter, or -1. Message thread. */
    virtual int parameterIndex(const juce::String&) const { return -1; }
    /** Sets a parameter from automation. Audio thread. */
    virtual void setParameter(int, float) noexcept {}
};

/** Base of all DSP units. Created and prepared on the message thread; `process` and `reset` run on
    the audio thread and must not lock, allocate or do I/O. */
class Instrument : public ExternalParameters {
public:
    virtual void prepare(double sampleRate) = 0;
    /** Adds to `output`, which has two channels. Events are sorted by offset. */
    virtual void process(juce::AudioBuffer<float>& output, int numSamples, std::span<const NoteEvent>, const ProcessContext&) = 0;
    /** Ends all notes; with `immediately`, without their release. */
    virtual void stopNotes(bool immediately) = 0;
    /** Samples by which the output is late. Message thread. */
    virtual int latency() const { return 0; }
};

class Effect : public ExternalParameters {
public:
    virtual void prepare(double sampleRate) = 0;
    /** Processes two channels in place. */
    virtual void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext&) = 0;
    virtual void reset() = 0;
    /** By how many dB the effect turns the sound down, for displays; nullptr if it does not. */
    virtual PeakMeter* reductionMeter() { return nullptr; }
    /** Samples by which the output is late. Message thread. */
    virtual int latency() const { return 0; }
};

std::unique_ptr<Instrument> createInstrument(const juce::String& type);
std::unique_ptr<Effect> createEffect(const juce::String& type);

} // namespace sonarium
