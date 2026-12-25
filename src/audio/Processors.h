#pragma once

#include "audio/SampleData.h"
#include "core/DeviceTypes.h"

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
};

/** What a processor needs besides its audio. Everything stays valid during the call. */
struct ProcessContext {
    std::span<const float> params;    // in DeviceType order, automation applied
    const SampleData* sample = nullptr;
    double bpm = 120.0;
    double songTicks = 0.0;
    bool playing = false;
    const juce::AudioBuffer<float>* sidechain = nullptr; // another track to listen to
};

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
    /** Samples by which the output is late. Message thread. */
    virtual int latency() const { return 0; }
};

std::unique_ptr<Instrument> createInstrument(const juce::String& type);
std::unique_ptr<Effect> createEffect(const juce::String& type);

} // namespace sonarium
