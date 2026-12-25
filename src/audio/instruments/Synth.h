#pragma once

#include "audio/instruments/Voices.h"

namespace sonarium {

constexpr int maxUnison = 7;

struct SynthVoice {
    static constexpr bool startsFromSilence = false;
    int tag = 0;
    juce::uint32 age = 0;
    Envelope amplitude, filter;
    int key = 60;
    Slide slide;
    float velocity = 0.0f;
    float phase1[maxUnison] {}, phase2[maxUnison] {};
    float s1[2] {}, s2[2] {}; // filter state per output channel

    bool active() const { return amplitude.active(); }
    float level() const { return amplitude.value() * velocity; }
    void start(int newKey, float newVelocity) {
        if (! active()) { // a stolen voice keeps its state, which avoids a click
            for (int i = 0; i < maxUnison; ++i) {
                phase1[i] = std::fmod(i * 0.377f, 1.0f);
                phase2[i] = std::fmod(0.25f + i * 0.618f, 1.0f);
            }
            s1[0] = s1[1] = s2[0] = s2[1] = 0.0f;
        }
        key = newKey;
        velocity = newVelocity * newVelocity;
        amplitude.start();
        filter.start();
    }
    void stop() { amplitude.stop(); filter.stop(); }
    void cut() { amplitude.cut(); }
    void kill() { amplitude.kill(); filter.kill(); }
};

/** Two band-limited oscillators with unison, noise, a resonant low-pass filter, two envelopes and an LFO. */
class Synth final : public VoicedInstrument<SynthVoice, 16> {
public:
    void prepare(double rate) override;

private:
    void beginBlock(const ProcessContext&) override;
    void renderVoices(juce::AudioBuffer<float>&, int start, int count, const ProcessContext&) override;

    double sampleRate = 44100.0;
    float lfoPhase = 0.0f, smoothedCutoff = 0.0f;
    juce::Random random { 1 };
};

} // namespace sonarium
