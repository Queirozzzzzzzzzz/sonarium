#include "audio/effects/Effects.h"
#include "audio/effects/EffectSupport.h"
#include "audio/effects/EqCurve.h"

/** Effects that shape the spectrum: equalizer, filter, saturator. */
namespace sonarium {
namespace {

class Equalizer final : public Effect {
public:
    void prepare(double rate) override { sampleRate = rate; reset(); }
    void reset() override { for (auto& b : bands) b.reset(); }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        std::array<float, 6> coefficients;
        for (int band = 0; band < eqBands; ++band) {
            if (! eqBand(band, context.params.data(), sampleRate, coefficients)) {
                bands[(size_t) band].reset();
                continue;
            }
            bands[(size_t) band].set(coefficients);
            bands[(size_t) band].process(audio, numSamples);
        }
    }

private:
    double sampleRate = 44100.0;
    std::array<Biquad, eqBands> bands;
};

class Filter final : public Effect {
public:
    void prepare(double rate) override { sampleRate = (float) rate; cutoff.prepare(rate); reset(); }
    void reset() override { std::fill(&state[0][0], &state[0][0] + 4, 0.0f); }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        const auto& p = context.params;
        const int mode = juce::roundToInt(p[filter::mode]);
        const float damping = 2.0f - 1.92f * p[filter::resonance];
        const float drive = 1.0f + 9.0f * p[filter::drive], makeup = 1.0f / std::sqrt(drive);
        float g = 0.0f, a = 0.0f;
        for (int i = 0; i < numSamples; ++i) {
            const float base = cutoff.next(p[filter::cutoff]);
            if (i % 16 == 0) {
                const float lfo = std::sin(juce::MathConstants<float>::twoPi * phase);
                const float hz = juce::jlimit(20.0f, sampleRate * 0.45f, base * std::pow(2.0f, lfo * p[filter::lfoDepth]));
                g = std::tan(juce::MathConstants<float>::pi * hz / sampleRate);
                a = 1.0f / (1.0f + g * (g + damping));
                phase += 16.0f * p[filter::lfoRate] / sampleRate;
                phase -= std::floor(phase);
            }
            for (int c = 0; c < 2; ++c) {
                auto& x = audio.getWritePointer(c)[i];
                auto* s = state[c];
                const float in = drive > 1.0f ? std::tanh(x * drive) * makeup : x;
                const float high = (in - (g + damping) * s[0] - s[1]) * a;
                const float band = g * high + s[0];
                const float low = g * band + s[1];
                s[0] = g * high + band;
                s[1] = g * band + low;
                x = mode == 0 ? low : mode == 1 ? band * damping : high;
            }
        }
    }

private:
    float sampleRate = 44100.0f, phase = 0.0f, state[2][2] {};
    Smoothed cutoff;
};

class Saturator final : public Effect {
public:
    void prepare(double rate) override { sampleRate = (float) rate; drive.prepare(rate); reset(); }
    void reset() override { tone[0] = tone[1] = 0.0f; }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        const auto& p = context.params;
        const float smoothing = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * p[saturator::tone] / sampleRate);
        const float output = dbToGain(p[saturator::output]), mix = p[saturator::mix], target = dbToGain(p[saturator::drive]);
        for (int i = 0; i < numSamples; ++i) {
            const float gain = drive.next(target), makeup = 1.0f / std::sqrt(gain);
            for (int c = 0; c < 2; ++c) {
                auto& x = audio.getWritePointer(c)[i];
                tone[c] += smoothing * (std::tanh(x * gain) * makeup - tone[c]);
                x += mix * (tone[c] * output - x);
            }
        }
    }

private:
    float sampleRate = 44100.0f, tone[2] {};
    Smoothed drive;
};

} // namespace

std::unique_ptr<Effect> createEqualizer() { return std::make_unique<Equalizer>(); }
std::unique_ptr<Effect> createFilter() { return std::make_unique<Filter>(); }
std::unique_ptr<Effect> createSaturator() { return std::make_unique<Saturator>(); }

} // namespace sonarium
