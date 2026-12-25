#include "audio/instruments/Sampler.h"

#include "shared/Units.h"

namespace sonarium {

void Sampler::prepare(double rate) {
    sampleRate = rate;
    for (auto& v : voices)
        v.envelope.setSampleRate(rate);
}

void Sampler::beginBlock(const ProcessContext& context) {
    const auto& p = context.params;
    oneShot = p[sampler::oneShot] >= 0.5f;
    if (context.sample != lastSample) { // positions refer to the old file
        stopNotes(true);
        lastSample = context.sample;
    }
    for (auto& v : voices)
        v.envelope.set(p[sampler::attack], p[sampler::decay], p[sampler::sustain], p[sampler::release]);
}

void Sampler::renderVoices(juce::AudioBuffer<float>& output, int start, int count, const ProcessContext& context) {
    if (context.sample == nullptr)
        return;
    const auto& p = context.params;
    const auto& sample = *context.sample;
    const int length = sample.length();
    const bool reverse = p[sampler::reverse] >= 0.5f, stereo = sample.audio.getNumChannels() > 1;
    const float* source[2] = { sample.audio.getReadPointer(0), sample.audio.getReadPointer(stereo ? 1 : 0) };
    const float level = dbToGain(p[sampler::gain]);
    const bool filtered = p[sampler::cutoff] < 19900.0f;
    const float smoothing = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * p[sampler::cutoff] / (float) sampleRate);
    auto* left = output.getWritePointer(0, start);
    auto* right = output.getWritePointer(1, start);

    for (auto& v : voices) {
        if (! v.active())
            continue;
        if (v.fresh) {
            v.fresh = false;
            v.position = p[sampler::start] * (length - 1);
        }
        const double step = sample.sampleRate / sampleRate * std::pow(2.0, (v.key - p[sampler::root] + p[sampler::tune] * 0.01) / 12.0);
        for (int i = 0; i < count; ++i) {
            if (v.position >= length) {
                v.kill();
                break;
            }
            const float gain = v.envelope.next() * v.gain * level;
            const double at = reverse ? length - 1 - v.position : v.position;
            float l = readInterpolated(source[0], length, at);
            float r = stereo ? readInterpolated(source[1], length, at) : l;
            if (filtered) {
                l = v.lowpass[0] += smoothing * (l - v.lowpass[0]);
                r = v.lowpass[1] += smoothing * (r - v.lowpass[1]);
            }
            left[i] += l * gain;
            right[i] += r * gain;
            v.position += step;
            if (! v.active())
                break;
        }
    }
}

} // namespace sonarium
