#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace sonarium {

/** Streams input audio to a WAV file from the audio thread, through a background writer. */
class Recorder {
public:
    Recorder() : writerThread("Recorder") {}
    ~Recorder() { stop(); }

    /** Message thread. */
    juce::Result start(const juce::File&, double sampleRate, int numChannels);
    void stop();
    bool isRecording() const { return active.load() != nullptr; }
    const juce::File& file() const { return target; }
    juce::int64 samplesWritten() const { return written; }
    /** Set when the disk could not keep up. */
    bool lostAudio() const { return overflow; }

    /** Audio thread. */
    void write(const float* const* inputs, int numInputs, int numSamples) noexcept;
    float inputPeak() noexcept { return peak.exchange(0.0f); }

private:
    using Writer = juce::AudioFormatWriter::ThreadedWriter;

    juce::TimeSliceThread writerThread;
    std::unique_ptr<Writer> writer;
    std::atomic<Writer*> active { nullptr };
    juce::SpinLock swapLock; // the audio thread only ever tries it
    std::atomic<juce::int64> written { 0 };
    std::atomic<bool> overflow { false };
    std::atomic<float> peak { 0.0f };
    int channels = 2;
    juce::File target;
};

} // namespace sonarium
