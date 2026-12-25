#include "audio/Slices.h"

#include "core/DeviceTypes.h"

#include <algorithm>

namespace sonarium {

/** How many dB each short frame is louder than the frames before it, after weakening the bass. */
static std::vector<float> risesOf(const juce::AudioBuffer<float>& audio, int frame, float emphasis) {
    const int frames = audio.getNumSamples() / frame, channels = audio.getNumChannels();
    std::vector<float> level((size_t) frames), rise((size_t) frames, 0.0f);
    float loudest = -200.0f;
    for (int i = 0; i < frames; ++i) {
        float sum = 1.0e-10f;
        for (int c = 0; c < channels; ++c) {
            const float* data = audio.getReadPointer(c, i * frame);
            float last = i > 0 ? data[-1] : data[0];
            for (int n = 0; n < frame; ++n) {
                const float value = data[n] - emphasis * last;
                last = data[n];
                sum += value * value;
            }
        }
        level[(size_t) i] = 10.0f * std::log10(sum / (float) (frame * channels));
        loudest = std::max(loudest, level[(size_t) i]);
    }
    for (int i = 0; i < frames; ++i) {
        if (level[(size_t) i] < loudest - 45.0f)
            continue;
        float before = i == 0 ? -100.0f : 0.0f;
        const int first = std::max(0, i - 4);
        for (int k = first; k < i; ++k)
            before += level[(size_t) k] / (float) (i - first);
        rise[(size_t) i] = level[(size_t) i] - std::max(before, loudest - 60.0f);
    }
    return rise;
}

std::vector<SampleData::Onset> findOnsets(const juce::AudioBuffer<float>& audio, double sampleRate) {
    // A hit is a sudden rise of the whole sound, or of its treble alone, as a long bass note hides hats.
    constexpr int frame = 256;
    const int frames = audio.getNumSamples() / frame, channels = audio.getNumChannels();
    auto rise = risesOf(audio, frame, 0.5f);
    const auto treble = risesOf(audio, frame, 0.97f);
    for (size_t i = 0; i < rise.size(); ++i)
        rise[i] = std::max(rise[i], treble[i]);
    std::vector<SampleData::Onset> onsets;
    const int apart = std::max(1, (int) (0.045 * sampleRate / frame));
    for (int i = 0; i < frames; ++i) {
        const float here = rise[(size_t) i];
        if (here < 3.0f)
            continue;
        bool highest = true;
        for (int k = std::max(0, i - apart); k <= std::min(frames - 1, i + apart) && highest; ++k)
            highest = k < i ? rise[(size_t) k] < here : rise[(size_t) k] <= here;
        if (! highest)
            continue;
        // The exact start: the first sample that reaches a part of the frame's peak.
        const int from = std::max(0, (i - 1) * frame);
        const float peak = audio.getMagnitude(i * frame, frame);
        int position = i * frame;
        for (int n = from; n < (i + 1) * frame; ++n) {
            float value = 0.0f;
            for (int c = 0; c < channels; ++c)
                value = std::max(value, std::abs(audio.getSample(c, n)));
            if (value >= peak * 0.2f) {
                position = std::max(0, n - 16);
                break;
            }
        }
        onsets.push_back({ position, std::min(1.0f, here / 30.0f) });
    }
    return onsets;
}

SliceList slicesFor(const SampleData& sample, std::span<const float> params) noexcept {
    SliceList list;
    const int length = sample.length();
    if (params[slicer::mode] >= 0.5f) {
        list.count = std::clamp((int) (params[slicer::parts] + 0.5f), 1, std::min(maxSlices, std::max(1, length)));
        for (int i = 0; i < list.count; ++i)
            list.starts[(size_t) i] = (int) ((juce::int64) length * i / list.count);
    } else {
        const float threshold = 1.0f - 0.95f * params[slicer::sensitivity];
        list.count = 1; // the file always starts with a slice
        for (const auto& onset : sample.onsets)
            if (onset.strength >= threshold && onset.position > (int) (0.03 * sample.sampleRate) && list.count < maxSlices)
                list.starts[(size_t) list.count++] = onset.position;
    }
    list.starts[(size_t) list.count] = length;
    return list;
}

} // namespace sonarium
