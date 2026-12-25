#pragma once

#include "audio/Processors.h"
#include "shared/Units.h"

#include <juce_dsp/juce_dsp.h>

namespace sonarium {

using Coefficients = juce::dsp::IIR::ArrayCoefficients<float>;

/** A stereo biquad (transposed direct form II) that can be retuned without allocating. */
class Biquad {
public:
    /** Takes { b0, b1, b2, a0, a1, a2 } as returned by juce's ArrayCoefficients. */
    void set(const std::array<float, 6>& c) {
        const float scale = 1.0f / c[3];
        b0 = c[0] * scale; b1 = c[1] * scale; b2 = c[2] * scale;
        a1 = c[4] * scale; a2 = c[5] * scale;
    }
    float process(int channel, float x) {
        auto* s = state[channel];
        const float y = b0 * x + s[0];
        s[0] = b1 * x - a1 * y + s[1];
        s[1] = b2 * x - a2 * y;
        return y;
    }
    void process(juce::AudioBuffer<float>& audio, int numSamples) {
        for (int c = 0; c < 2; ++c) {
            auto* data = audio.getWritePointer(c);
            for (int i = 0; i < numSamples; ++i)
                data[i] = process(c, data[i]);
        }
    }
    void reset() { std::fill(&state[0][0], &state[0][0] + 4, 0.0f); }

private:
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float state[2][2] {};
};

/** Moves towards its target over about 20 ms, to hide steps in a parameter. */
class Smoothed {
public:
    void prepare(double sampleRate) { factor = 1.0f - std::exp(-1.0f / (0.02f * (float) sampleRate)); value = -1.0e9f; }
    float next(float target) {
        if (value < -1.0e8f)
            value = target;
        return value += factor * (target - value);
    }

private:
    float value = -1.0e9f, factor = 1.0f;
};

/** A circular stereo buffer with interpolated reads. */
class DelayBuffer {
public:
    void prepare(int maxSamples) { audio.setSize(2, juce::nextPowerOfTwo(maxSamples + 4)); reset(); }
    void reset() { audio.clear(); position = 0; }
    void push(float left, float right) {
        position = (position + 1) & mask();
        audio.setSample(0, position, left);
        audio.setSample(1, position, right);
    }
    /** The value pushed `delay` samples ago; 0 is the latest. */
    float read(int channel, float delay) const {
        const int whole = (int) delay;
        const float fraction = delay - (float) whole;
        const auto* data = audio.getReadPointer(channel);
        const float a = data[(position - whole) & mask()], b = data[(position - whole - 1) & mask()];
        return a + fraction * (b - a);
    }

private:
    int mask() const { return audio.getNumSamples() - 1; }
    juce::AudioBuffer<float> audio;
    int position = 0;
};

} // namespace sonarium
