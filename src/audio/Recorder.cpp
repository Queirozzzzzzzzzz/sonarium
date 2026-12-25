#include "audio/Recorder.h"

namespace sonarium {

juce::Result Recorder::start(const juce::File& file, double sampleRate, int numChannels) {
    stop();
    file.getParentDirectory().createDirectory();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (stream == nullptr)
        return juce::Result::fail("Could not create " + file.getFullPathName());
    channels = juce::jlimit(1, 2, numChannels);
    auto format = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions {}.withSampleRate(sampleRate)
                                                                     .withNumChannels(channels).withBitsPerSample(24));
    if (format == nullptr)
        return juce::Result::fail("Could not record to " + file.getFullPathName());
    target = file;
    written = 0;
    overflow = false;
    writerThread.startThread();
    writer = std::make_unique<Writer>(format.release(), writerThread, 1 << 17);
    active = writer.get();
    return juce::Result::ok();
}

void Recorder::stop() {
    {
        const juce::SpinLock::ScopedLockType lock(swapLock); // waits for a write in progress
        active = nullptr;
    }
    writer.reset(); // writes what is still buffered
    writerThread.stopThread(5000);
}

void Recorder::write(const float* const* inputs, int numInputs, int numSamples) noexcept {
    if (numInputs <= 0)
        return;
    float loudest = peak.load();
    for (int c = 0; c < std::min(2, numInputs); ++c) {
        const auto range = juce::FloatVectorOperations::findMinAndMax(inputs[c], numSamples);
        loudest = std::max({ loudest, range.getEnd(), -range.getStart() });
    }
    peak = loudest;

    const juce::SpinLock::ScopedTryLockType lock(swapLock);
    if (auto* w = lock.isLocked() ? active.load() : nullptr) {
        const float* sources[2] = { inputs[0], inputs[numInputs > 1 ? 1 : 0] };
        if (w->write(sources, numSamples))
            written += numSamples;
        else
            overflow = true;
    }
}

} // namespace sonarium
