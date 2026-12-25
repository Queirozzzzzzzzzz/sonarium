#pragma once

#include "audio/instruments/Voices.h"

namespace sonarium {

struct SamplerVoice {
    static constexpr bool startsFromSilence = true;
    int tag = 0;
    juce::uint32 age = 0;
    Envelope envelope;
    double position = 0.0; // in playing order; a ping-pong loop counts its way back upwards too
    int key = 60;
    Slide slide;
    float gain = 0.0f;
    bool fresh = false; // the start position is set when rendering, where the sample is known
    float lowpass[2] {};

    bool active() const { return envelope.active(); }
    float level() const { return envelope.value() * gain; }
    void start(int newKey, float velocity) {
        key = newKey;
        gain = velocity * velocity; // a perceptually even response
        fresh = true;
        lowpass[0] = lowpass[1] = 0.0f;
        envelope.kill();
        envelope.start();
    }
    void stop() { envelope.stop(); }
    void cut() { envelope.cut(); }
    void kill() { envelope.kill(); }
};

/** Plays one sample at the pitch of each note. */
class Sampler final : public VoicedInstrument<SamplerVoice, 32> {
public:
    void prepare(double rate) override;

private:
    void beginBlock(const ProcessContext&) override;
    void renderVoices(juce::AudioBuffer<float>&, int start, int count, const ProcessContext&) override;
    bool holdsNotes() const override { return ! oneShot || looped; } // a loop would never end by itself

    double sampleRate = 44100.0;
    const SampleData* lastSample = nullptr;
    bool oneShot = true, looped = false;
};

} // namespace sonarium
