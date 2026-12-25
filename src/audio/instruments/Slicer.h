#pragma once

#include "audio/Slices.h"
#include "audio/instruments/Sampler.h"

namespace sonarium {

/** Cuts one file into pieces; every key plays another piece at its original pitch. */
class Slicer final : public VoicedInstrument<SamplerVoice, 32> {
public:
    void prepare(double rate) override;

private:
    void beginBlock(const ProcessContext&) override;
    void renderVoices(juce::AudioBuffer<float>&, int start, int count, const ProcessContext&) override;
    bool holdsNotes() const override { return gated; }

    double sampleRate = 44100.0;
    const SampleData* lastSample = nullptr;
    SliceList slices;
    bool gated = false;
};

} // namespace sonarium
