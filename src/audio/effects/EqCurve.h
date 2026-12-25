#pragma once

#include "core/DeviceTypes.h"
#include "shared/Units.h"

#include <juce_dsp/juce_dsp.h>

namespace sonarium {

constexpr int eqBands = 6;

/** Computes one band as { b0, b1, b2, a0, a1, a2 }. Returns false if the band does nothing.
    Used by the equalizer itself and by its editor, so the curve on screen is what is heard. */
inline bool eqBand(int band, const float* p, double sampleRate, std::array<float, 6>& out) {
    using C = juce::dsp::IIR::ArrayCoefficients<float>;
    const auto hz = [&](int index) { return std::min(p[index], (float) sampleRate * 0.45f); };
    const auto gain = [&](int index) { return dbToGain(p[index]); };
    switch (band) {
        case 0: if (p[eq::lowCut] <= 10.5f) return false; out = C::makeHighPass(sampleRate, hz(eq::lowCut)); return true;
        case 1: if (p[eq::lowGain] == 0.0f) return false; out = C::makeLowShelf(sampleRate, hz(eq::lowFreq), 0.707f, gain(eq::lowGain)); return true;
        case 2: if (p[eq::midGain] == 0.0f) return false; out = C::makePeakFilter(sampleRate, hz(eq::midFreq), p[eq::midQ], gain(eq::midGain)); return true;
        case 3: if (p[eq::highMidGain] == 0.0f) return false; out = C::makePeakFilter(sampleRate, hz(eq::highMidFreq), p[eq::highMidQ], gain(eq::highMidGain)); return true;
        case 4: if (p[eq::highGain] == 0.0f) return false; out = C::makeHighShelf(sampleRate, hz(eq::highFreq), 0.707f, gain(eq::highGain)); return true;
        case 5: if (p[eq::highCut] >= 19900.0f) return false; out = C::makeLowPass(sampleRate, hz(eq::highCut)); return true;
        default: return false;
    }
}

/** The gain of the whole equalizer at one frequency, in dB. */
inline float eqResponse(const float* params, double sampleRate, double frequency) {
    double magnitude = 1.0;
    std::array<float, 6> c;
    for (int band = 0; band < eqBands; ++band)
        if (eqBand(band, params, sampleRate, c)) {
            const auto z = std::polar(1.0, -juce::MathConstants<double>::twoPi * frequency / sampleRate);
            magnitude *= std::abs(((double) c[0] + (double) c[1] * z + (double) c[2] * z * z) / ((double) c[3] + (double) c[4] * z + (double) c[5] * z * z));
        }
    return gainToDb((float) magnitude);
}

} // namespace sonarium
