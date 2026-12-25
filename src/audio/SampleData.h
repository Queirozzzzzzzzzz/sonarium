#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <memory>
#include <vector>

namespace sonarium {

/** A decoded audio file. Immutable once shared, so any thread may read it. */
struct SampleData {
    juce::AudioBuffer<float> audio; // one or two channels
    double sampleRate = 44100.0;

    /** Lowest and highest value of every block of `peakBlock` samples, for drawing. */
    static constexpr int peakBlock = 256;
    std::vector<juce::Range<float>> peaks;

    int length() const { return audio.getNumSamples(); }
    double seconds() const { return length() / sampleRate; }
};
using SamplePtr = std::shared_ptr<const SampleData>;

/** Four-point Hermite interpolation. Positions outside the sample read as silence. */
inline float readInterpolated(const float* data, int length, double position) noexcept {
    const int i = (int) std::floor(position);
    const float f = (float) (position - i);
    const auto at = [&](int index) { return index >= 0 && index < length ? data[index] : 0.0f; };
    const float a = at(i - 1), b = at(i), c = at(i + 1), d = at(i + 2);
    const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
    return ((c3 * f + c2) * f + c1) * f + b;
}

} // namespace sonarium
