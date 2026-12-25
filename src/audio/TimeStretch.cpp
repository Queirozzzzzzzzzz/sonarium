#include "audio/TimeStretch.h"

#include <cmath>

namespace sonarium {

namespace {

using Buffer = juce::AudioBuffer<float>;

/** Time stretching by overlapping short pieces, each moved a little to where it best continues
    the one before (WSOLA). Keeps the pitch and works for drums as well as for melodies. */
bool stretch(const Buffer& in, Buffer& out, double speed, double sampleRate, const std::atomic<bool>* cancelled) {
    constexpr int coarse = 4; // the search first runs on every fourth sample
    const int hop = juce::roundToInt(sampleRate * 0.02), reach = juce::roundToInt(sampleRate * 0.012);
    const int length = in.getNumSamples(), channels = in.getNumChannels();
    const int outLength = std::max(1, juce::roundToInt(length / speed));
    out.setSize(channels, outLength);
    out.clear();

    // Padding with silence keeps every read inside the buffer.
    const int margin = 3 * hop + 2 * reach + coarse;
    Buffer padded(channels, length + 2 * margin);
    padded.clear();
    std::vector<float> mono((size_t) padded.getNumSamples());
    for (int c = 0; c < channels; ++c) {
        padded.copyFrom(c, margin, in, c, 0, length);
        juce::FloatVectorOperations::add(mono.data(), padded.getReadPointer(c), (int) mono.size());
    }
    std::vector<float> small(mono.size() / coarse);
    for (size_t i = 0; i < small.size(); ++i)
        small[i] = 0.25f * (mono[i * coarse] + mono[i * coarse + 1] + mono[i * coarse + 2] + mono[i * coarse + 3]);

    const auto similarity = [](const float* a, const float* b, int n) {
        float product = 0.0f, energy = 1.0e-9f;
        for (int i = 0; i < n; ++i) {
            product += a[i] * b[i];
            energy += b[i] * b[i];
        }
        return product / std::sqrt(energy);
    };
    std::vector<float> window((size_t) hop * 2);
    for (int i = 0; i < hop * 2; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::pi * ((float) i + 0.5f) / (float) hop);

    const int lastStart = padded.getNumSamples() - 2 * hop - reach - coarse;
    int previous = 0;
    for (int frame = 0; (frame - 1) * hop < outLength; ++frame) {
        if (cancelled != nullptr && cancelled->load(std::memory_order_relaxed))
            return false;
        const int outStart = (frame - 1) * hop; // the first piece only fades in before the start
        const int ideal = std::clamp(margin + juce::roundToInt(outStart * speed), reach + coarse, lastStart);
        int best = ideal;
        if (frame > 0) {
            const int wanted = std::min(previous + hop, lastStart); // what would follow naturally
            float highest = -1.0e9f;
            for (int shift = -reach; shift <= reach; shift += coarse) {
                const float score = similarity(small.data() + wanted / coarse, small.data() + (ideal + shift) / coarse, hop / coarse);
                if (score > highest) {
                    highest = score;
                    best = ideal + shift;
                }
            }
            const int around = best;
            highest = -1.0e9f;
            for (int at = around - coarse; at <= around + coarse; ++at) {
                const float score = similarity(mono.data() + wanted, mono.data() + at, hop);
                if (score > highest) {
                    highest = score;
                    best = at;
                }
            }
        }
        const int from = std::max(0, -outStart), to = std::min(2 * hop, outLength - outStart);
        for (int c = 0; c < channels; ++c)
            if (to > from)
                juce::FloatVectorOperations::addWithMultiply(out.getWritePointer(c, outStart + from), padded.getReadPointer(c, best + from), window.data() + from, to - from);
        previous = best;
    }
    return true;
}

/** Reads faster or slower, which changes length and pitch together. */
Buffer resample(const Buffer& in, double step, double sampleRate) {
    Buffer source(in);
    if (step > 1.0) // remove what would fold back as noise
        for (int c = 0; c < source.getNumChannels(); ++c)
            for (const double q : { 0.5412, 1.3066 }) {
                juce::IIRFilter filter;
                filter.setCoefficients(juce::IIRCoefficients::makeLowPass(sampleRate, 0.45 * sampleRate / step, q));
                filter.processSamples(source.getWritePointer(c), source.getNumSamples());
            }
    Buffer out(in.getNumChannels(), std::max(1, juce::roundToInt(in.getNumSamples() / step)));
    for (int c = 0; c < out.getNumChannels(); ++c)
        for (int i = 0; i < out.getNumSamples(); ++i)
            out.setSample(c, i, readInterpolated(source.getReadPointer(c), source.getNumSamples(), i * step));
    return out;
}

} // namespace

SamplePtr makeVariant(const SampleData& source, const SampleVariant& variant, const std::atomic<bool>* cancelled) {
    auto result = std::make_shared<SampleData>();
    result->sampleRate = source.sampleRate;
    const double step = std::pow(2.0, variant.pitch / 12.0);
    if (std::abs(variant.speed - step) > 1.0e-6) {
        if (! stretch(source.audio, result->audio, variant.speed / step, source.sampleRate, cancelled))
            return {};
    } else {
        result->audio = source.audio;
    }
    if (std::abs(step - 1.0) > 1.0e-6)
        result->audio = resample(result->audio, step, source.sampleRate);
    if (variant.reverse)
        result->audio.reverse(0, result->audio.getNumSamples());
    result->findPeaks();
    return result;
}

static juce::String lastNumber(const juce::String& text) {
    int start = text.length();
    while (start > 0 && juce::String("0123456789.").containsChar(text[start - 1]))
        --start;
    return text.substring(start);
}

double guessTempo(double seconds, const juce::String& name) {
    if (const auto before = name.upToFirstOccurrenceOf("bpm", false, true); before.length() < name.length()) {
        const auto number = lastNumber(before.trimCharactersAtEnd(" _-"));
        if (const double tempo = number.getDoubleValue(); tempo >= 40.0 && tempo <= 300.0)
            return tempo;
    }
    // Loops last 1, 2, 4, 8... beats, and only one of these gives a tempo between 80 and 160.
    double tempo = 60.0 / std::max(0.001, seconds);
    while (tempo < 80.0)
        tempo *= 2.0;
    while (tempo >= 160.0)
        tempo *= 0.5;
    return tempo;
}

} // namespace sonarium
