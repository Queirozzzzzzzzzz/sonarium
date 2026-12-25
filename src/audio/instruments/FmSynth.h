#pragma once

#include "audio/instruments/Voices.h"

namespace sonarium {

struct FmVoice {
    static constexpr bool startsFromSilence = false;
    int tag = 0;
    juce::uint32 age = 0;
    Envelope amplitude, b, c;
    int key = 60;
    Slide slide;
    float velocity = 0.0f;
    float phaseA[2] {}, phaseB = 0.0f, phaseC = 0.0f, lastC = 0.0f; // the carrier runs once per side

    bool active() const { return amplitude.active(); }
    float level() const { return amplitude.value() * velocity; }
    void start(int newKey, float newVelocity) {
        if (! active())
            phaseA[0] = phaseA[1] = phaseB = phaseC = lastC = 0.0f;
        key = newKey;
        velocity = newVelocity;
        amplitude.start();
        b.start();
        c.start();
    }
    void stop() { amplitude.stop(); b.stop(); c.stop(); }
    void cut() { amplitude.cut(); }
    void kill() { amplitude.kill(); b.kill(); c.kill(); }
};

/** Frequency modulation with three sine oscillators: A is heard, B and C colour it. */
class FmSynth final : public VoicedInstrument<FmVoice, 16> {
public:
    void prepare(double rate) override;

private:
    void beginBlock(const ProcessContext&) override;
    void renderVoices(juce::AudioBuffer<float>&, int start, int count, const ProcessContext&) override;

    double sampleRate = 44100.0;
    float lfoPhase = 0.0f, amountB = -1.0f, amountC = -1.0f; // smoothed
    float constant[2] {};                                     // part of the sound on each side, which is taken away
};

} // namespace sonarium
