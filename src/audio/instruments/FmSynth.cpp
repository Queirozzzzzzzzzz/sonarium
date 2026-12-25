#include "audio/instruments/FmSynth.h"

#include "shared/Units.h"

namespace sonarium {

static inline float sine(float phase) { return sineOf(phase); }
/** Steps are smaller than one cycle. */
static inline void advance(float& phase, float step) { phase += step; if (phase >= 1.0f) phase -= 1.0f; }

void FmSynth::prepare(double rate) {
    sampleRate = rate;
    for (auto& v : voices)
        for (auto* e : { &v.amplitude, &v.b, &v.c })
            e->setSampleRate(rate);
}

void FmSynth::beginBlock(const ProcessContext& context) {
    const auto& p = context.params;
    setPlaying(p[fm::mono] >= 0.5f, p[fm::glide] * 0.001f * (float) sampleRate);
    for (auto& v : voices) {
        v.amplitude.set(p[fm::attack], p[fm::decay], p[fm::sustain], p[fm::release]);
        v.b.set(p[fm::attack], p[fm::decayB], p[fm::sustainB], p[fm::release]);
        v.c.set(p[fm::attack], p[fm::decayC], p[fm::sustainC], p[fm::release]);
    }
}

void FmSynth::renderVoices(juce::AudioBuffer<float>& output, int start, int count, const ProcessContext& context) {
    constexpr int chunk = 16;                      // pitch and amounts are updated this often
    constexpr float strongest = 1.6f;              // how far a modulator moves the phase, in cycles
    const auto& p = context.params;
    const int algorithm = juce::roundToInt(p[fm::algorithm]);
    const float rate = (float) sampleRate, level = 0.28f * dbToGain(p[fm::gain]);
    const float feedback = p[fm::feedback] * p[fm::feedback] * 0.25f, touch = p[fm::touch];
    if (amountB < 0.0f) {
        amountB = p[fm::amountB];
        amountC = p[fm::amountC];
    }
    auto* const left = output.getWritePointer(0, start);
    auto* const right = output.getWritePointer(1, start);

    for (int offset = 0; offset < count; offset += chunk) {
        const int n = std::min(chunk, count - offset);
        const float lfo = sine(lfoPhase), approach = 1.0f - std::exp(-(float) n / (0.005f * rate));
        advance(lfoPhase, p[fm::lfoRate] * (float) n / rate);
        amountB += (p[fm::amountB] - amountB) * approach;
        amountC += (p[fm::amountC] - amountC) * approach;
        // The two sides swing against each other, like the tremolo of an electric piano
        const float swing = p[fm::tremolo] * 0.5f, panLeft = 1.0f - swing + swing * lfo, panRight = 1.0f - swing - swing * lfo;

        for (auto& v : voices) {
            if (! v.active())
                continue;
            const double pitch = v.key + v.slide.value() + context.pitch + lfo * p[fm::lfoPitch] * 0.01, apart = p[fm::spread] * 0.005;
            v.slide.advance(n);
            const float base = (float) (keyToHz(pitch) / sampleRate); // cycles per sample
            const float stepLeft = std::min(0.45f, (float) (keyToHz(pitch - apart) / sampleRate)), stepRight = std::min(0.45f, (float) (keyToHz(pitch + apart) / sampleRate));
            const float stepB = std::min(0.45f, base * p[fm::ratioB]), stepC = std::min(0.45f, base * p[fm::ratioC]);
            // Overtones reach about (index + 1) times the modulator's frequency; more than fits below half
            // the sample rate would fold back as noise.
            const auto reach = [](float depth, float step) { return depth > 0.0f ? (depth * juce::MathConstants<float>::twoPi + 1.0f) * step : 0.0f; };
            const auto depth = [&](float amount, float step, float space) {
                const float room = std::max(0.0f, space / step - 1.0f) / juce::MathConstants<float>::twoPi;
                return std::min(room, strongest * amount * amount * (1.0f - touch + touch * v.velocity));
            };
            constexpr float top = 0.47f;
            const bool stacked = algorithm == 1, separate = algorithm == 2;
            float depthB, depthC;
            if (stacked) {
                depthC = depth(amountC, stepC, top - stepB);
                depthB = depth(amountB, stepB + reach(depthC, stepC), top - base);
            } else {
                depthB = depth(amountB, stepB, top - base);
                depthC = separate ? amountC : depth(amountC, stepC, top - base - reach(depthB, stepB));
            }
            const float loudness = v.velocity * v.velocity * level * (separate ? 0.7f : 1.0f);

            for (int i = 0; i < n; ++i) {
                const float c = sine(v.phaseC + feedback * v.lastC) * v.c.next();
                v.lastC = c;
                const float b = sine(v.phaseB + (stacked ? depthC * c : 0.0f)) * v.b.next();
                const float shift = depthB * b + (algorithm == 0 ? depthC * c : 0.0f), extra = separate ? depthC * c : 0.0f;
                const float gain = v.amplitude.next() * loudness;
                left[offset + i] += (sine(v.phaseA[0] + shift) + extra) * gain * panLeft;
                right[offset + i] += (sine(v.phaseA[1] + shift) + extra) * gain * panRight;
                advance(v.phaseA[0], stepLeft);
                advance(v.phaseA[1], stepRight);
                advance(v.phaseB, stepB);
                advance(v.phaseC, stepC);
            }
        }
    }

    // Where a modulator has the pitch of the note, the wave leans to one side: inaudible, but it takes room
    // from everything else and thumps when a note ends.
    const float follow = juce::MathConstants<float>::twoPi * 8.0f / rate;
    for (int c = 0; c < 2; ++c) {
        auto* const samples = c == 0 ? left : right;
        float mean = std::isfinite(constant[c]) && std::abs(constant[c]) > 1.0e-6f ? constant[c] : 0.0f;
        for (int i = 0; i < count; ++i) {
            samples[i] -= mean;
            mean += follow * samples[i];
        }
        constant[c] = mean;
    }
}

} // namespace sonarium
