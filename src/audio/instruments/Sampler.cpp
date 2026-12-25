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
    setPlaying(p[sampler::mono] >= 0.5f, p[sampler::glide] * 0.001f * (float) sampleRate);
    // A one-shot voice has forgotten the end of its note, so it must not fall into a loop
    if (const bool loops = p[sampler::loop] >= 0.5f; loops != std::exchange(looped, loops) && loops)
        stopNotes(false);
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
    const double first = p[sampler::start] * (length - 1);
    const double end = std::min<double>(length, std::max(p[sampler::end] * (double) length, first + 1.0));
    const bool pingPong = p[sampler::loop] >= 1.5f;
    const double loopStart = std::min<double>(p[sampler::loopStart] * (double) length, std::max(0.0, end - 32.0));
    const double loopLength = end - loopStart;
    // The end of a forward loop blends into what comes before its start, so that the jump is not heard
    const double fade = looped && ! pingPong ? p[sampler::loopFade] * std::min(loopLength, loopStart) : 0.0;
    const auto read = [&](int channel, double position) { return readInterpolated(source[channel], length, reverse ? length - 1 - position : position); };
    auto* left = output.getWritePointer(0, start);
    auto* right = output.getWritePointer(1, start);

    for (auto& v : voices) {
        if (! v.active())
            continue;
        if (v.fresh) {
            v.fresh = false;
            v.position = first;
        }
        const auto stepNow = [&] { return sample.sampleRate / sampleRate * std::pow(2.0, (v.key + v.slide.value() + context.pitch - p[sampler::root] + p[sampler::tune] * 0.01) / 12.0); };
        double step = stepNow();
        const double softEnd = ! looped && end < length ? step * sampleRate * 0.002 : 0.0; // a cut sound ends without a click
        for (int i = 0; i < count; ++i) {
            if (i % 16 == 0 && v.slide.value() != 0.0f) {
                v.slide.advance(std::min(16, count - i));
                step = stepNow();
            }
            double at = v.position;
            if (looped && at >= end) {
                const double turn = pingPong ? 2.0 * loopLength : loopLength;
                const double inLoop = std::fmod(at - loopStart, turn);
                if (at >= loopStart + turn)
                    v.position = loopStart + inLoop;
                at = loopStart + (inLoop > loopLength ? turn - inLoop : inLoop);
            } else if (at >= end) {
                v.kill();
                break;
            }
            float gain = v.envelope.next() * v.gain * level;
            if (end - at < softEnd)
                gain *= (float) ((end - at) / softEnd);
            float l = read(0, at), r = stereo ? read(1, at) : l;
            if (end - at < fade) {
                const float in = (float) (1.0 - (end - at) / fade), fadeIn = std::sqrt(in), fadeOut = std::sqrt(1.0f - in);
                const float before = read(0, at - loopLength);
                l = l * fadeOut + before * fadeIn;
                r = r * fadeOut + (stereo ? read(1, at - loopLength) : before) * fadeIn;
            }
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
