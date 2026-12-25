#include "audio/instruments/Slicer.h"

#include "shared/Units.h"

namespace sonarium {

void Slicer::prepare(double rate) {
    sampleRate = rate;
    for (auto& v : voices)
        v.envelope.setSampleRate(rate);
}

void Slicer::beginBlock(const ProcessContext& context) {
    const auto& p = context.params;
    gated = p[slicer::gate] >= 0.5f;
    if (context.sample != lastSample) { // positions refer to the old file
        stopNotes(true);
        lastSample = context.sample;
    }
    if (context.sample != nullptr)
        slices = slicesFor(*context.sample, p);
    for (auto& v : voices)
        v.envelope.set(p[slicer::attack], 1.0f, 1.0f, p[slicer::release]);
}

void Slicer::renderVoices(juce::AudioBuffer<float>& output, int start, int count, const ProcessContext& context) {
    if (context.sample == nullptr)
        return;
    const auto& p = context.params;
    const auto& sample = *context.sample;
    const bool reverse = p[slicer::reverse] >= 0.5f, stereo = sample.audio.getNumChannels() > 1;
    const float* source[2] = { sample.audio.getReadPointer(0), sample.audio.getReadPointer(stereo ? 1 : 0) };
    const float level = dbToGain(p[slicer::gain]);
    const double step = sample.sampleRate / sampleRate * std::pow(2.0, (p[slicer::tune] + context.pitch) / 12.0);
    const double fade = 0.002 * sample.sampleRate; // no click where a piece is cut off
    auto* left = output.getWritePointer(0, start);
    auto* right = output.getWritePointer(1, start);

    for (auto& v : voices) {
        if (! v.active())
            continue;
        const int slice = v.key - firstSliceKey;
        if (slice < 0 || slice >= slices.count) {
            v.kill();
            continue;
        }
        if (v.fresh) {
            v.fresh = false;
            v.position = 0.0; // within the slice
        }
        const int from = slices.starts[(size_t) slice], length = slices.starts[(size_t) slice + 1] - from;
        for (int i = 0; i < count; ++i) {
            const double remaining = length - v.position;
            if (remaining <= 0.0) {
                v.kill();
                break;
            }
            const float gain = v.envelope.next() * v.gain * level * (remaining < fade ? (float) (remaining / fade) : 1.0f);
            const double at = from + (reverse ? remaining - 1.0 : v.position);
            const float l = readInterpolated(source[0], sample.length(), at);
            left[i] += l * gain;
            right[i] += (stereo ? readInterpolated(source[1], sample.length(), at) : l) * gain;
            v.position += step;
            if (! v.active())
                break;
        }
    }
}

} // namespace sonarium
