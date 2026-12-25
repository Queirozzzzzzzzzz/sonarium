#include "audio/instruments/Synth.h"

#include "shared/Units.h"

namespace sonarium {

/** Smooths the jump of a waveform over the two samples around it (PolyBLEP). */
static inline float blep(float phase, float step) {
    if (phase < step) {
        const float t = phase / step;
        return t + t - t * t - 1.0f;
    }
    if (phase > 1.0f - step) {
        const float t = (phase - 1.0f) / step;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static inline float oscillator(int wave, float phase, float step) {
    switch (wave) {
        case 0: return std::sin(juce::MathConstants<float>::twoPi * phase);
        case 1: return 4.0f * std::abs(phase - 0.5f) - 1.0f;
        case 2: return 2.0f * phase - 1.0f - blep(phase, step);
        default: {
            const float width = wave == 3 ? 0.5f : 0.25f;
            const float shifted = phase + 1.0f - width;
            const float raw = (phase < width ? 1.0f : -1.0f) + blep(phase, step) - blep(shifted - std::floor(shifted), step);
            return raw - (2.0f * width - 1.0f); // without its constant part
        }
    }
}

void Synth::prepare(double rate) {
    sampleRate = rate;
    for (auto& v : voices) {
        v.amplitude.setSampleRate(rate);
        v.filter.setSampleRate(rate);
    }
}

void Synth::beginBlock(const ProcessContext& context) {
    const auto& p = context.params;
    setPlaying(p[synth::mono] >= 0.5f, p[synth::glide] * 0.001f * (float) sampleRate);
    for (auto& v : voices) {
        v.amplitude.set(p[synth::attack], p[synth::decay], p[synth::sustain], p[synth::release]);
        v.filter.set(p[synth::filterAttack], p[synth::filterDecay], p[synth::filterSustain], p[synth::filterRelease]);
    }
}

void Synth::renderVoices(juce::AudioBuffer<float>& output, int start, int count, const ProcessContext& context) {
    constexpr int chunk = 16; // pitch and filter are updated this often
    const auto& p = context.params;
    const int wave1 = juce::roundToInt(p[synth::osc1Wave]), wave2 = juce::roundToInt(p[synth::osc2Wave]);
    const int unison = juce::jlimit(1, maxUnison, juce::roundToInt(p[synth::unison]));
    const float mix2 = p[synth::oscMix], mix1 = 1.0f - mix2, noise = p[synth::noise];
    const float level = 0.35f * dbToGain(p[synth::gain]) / std::sqrt((float) unison);
    const float drive = 1.0f + p[synth::drive] * 8.0f, driveMakeup = 1.0f / std::sqrt(drive);
    const float damping = 2.0f - 1.92f * p[synth::resonance];
    const float rate = (float) sampleRate;
    if (smoothedCutoff <= 0.0f)
        smoothedCutoff = p[synth::cutoff];

    auto* left = output.getWritePointer(0, start);
    auto* right = output.getWritePointer(1, start);

    for (int offset = 0; offset < count; offset += chunk) {
        const int n = std::min(chunk, count - offset);
        const float lfo = std::sin(juce::MathConstants<float>::twoPi * lfoPhase);
        lfoPhase += p[synth::lfoRate] * (float) n / rate;
        lfoPhase -= std::floor(lfoPhase);
        smoothedCutoff += (p[synth::cutoff] - smoothedCutoff) * (1.0f - std::exp(-(float) n / (0.005f * rate)));

        for (auto& v : voices) {
            if (! v.active())
                continue;
            const double pitch = v.key + v.slide.value() + context.pitch + lfo * p[synth::lfoPitch] * 0.01;
            v.slide.advance(n);
            float step1[maxUnison], step2[maxUnison], panLeft[maxUnison], panRight[maxUnison];
            for (int u = 0; u < unison; ++u) {
                const float place = unison > 1 ? 2.0f * u / (unison - 1) - 1.0f : 0.0f; // -1..1
                const double detune = place * p[synth::spread] * 0.01;
                step1[u] = std::min(0.45f, (float) (keyToHz(pitch + detune + 12.0 * p[synth::osc1Octave]) / sampleRate));
                step2[u] = std::min(0.45f, (float) (keyToHz(pitch + detune + 12.0 * p[synth::osc2Octave] + p[synth::osc2Detune] * 0.01) / sampleRate));
                panLeft[u] = 1.0f - 0.6f * std::max(0.0f, place);
                panRight[u] = 1.0f + 0.6f * std::min(0.0f, place);
            }
            const float octaves = p[synth::envAmount] * v.filter.value() + lfo * p[synth::lfoCutoff];
            const float cutoff = juce::jlimit(20.0f, rate * 0.45f, smoothedCutoff * std::pow(2.0f, octaves));
            const float g = std::tan(juce::MathConstants<float>::pi * cutoff / rate);
            const float a = 1.0f / (1.0f + g * (g + damping));

            for (int i = 0; i < n; ++i) {
                float in[2] {};
                for (int u = 0; u < unison; ++u) {
                    const float x = mix1 * oscillator(wave1, v.phase1[u], step1[u]) + mix2 * oscillator(wave2, v.phase2[u], step2[u]);
                    in[0] += x * panLeft[u];
                    in[1] += x * panRight[u];
                    v.phase1[u] += step1[u];
                    v.phase2[u] += step2[u];
                    if (v.phase1[u] >= 1.0f) v.phase1[u] -= 1.0f;
                    if (v.phase2[u] >= 1.0f) v.phase2[u] -= 1.0f;
                }
                if (noise > 0.0f) {
                    const float x = noise * (random.nextFloat() * 2.0f - 1.0f);
                    in[0] += x;
                    in[1] += x;
                }
                const float gain = v.amplitude.next() * v.velocity * level;
                v.filter.next();
                float out[2];
                for (int c = 0; c < 2; ++c) {
                    const float x = drive > 1.0f ? std::tanh(in[c] * drive) * driveMakeup : in[c];
                    const float high = (x - (g + damping) * v.s1[c] - v.s2[c]) * a;
                    const float band = g * high + v.s1[c];
                    const float low = g * band + v.s2[c];
                    v.s1[c] = g * high + band;
                    v.s2[c] = g * band + low;
                    out[c] = low;
                }
                left[offset + i] += out[0] * gain;
                right[offset + i] += out[1] * gain;
            }
        }
    }
}

} // namespace sonarium
