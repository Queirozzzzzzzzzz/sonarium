#include "audio/effects/Effects.h"
#include "audio/effects/EffectSupport.h"

/** Compressor and limiter. Both react to the louder channel, so the stereo image stays put. */
namespace sonarium {
namespace {

class Compressor final : public Effect {
public:
    void prepare(double rate) override { sampleRate = (float) rate; reset(); }
    void reset() override { reduction = 0.0f; }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        const auto& p = context.params;
        const float slope = 1.0f - 1.0f / p[compressor::ratio];
        const float attack = coefficient(p[compressor::attack]), release = coefficient(p[compressor::release]);
        const float makeup = p[compressor::makeup], mix = p[compressor::mix];
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        const auto& key = context.sidechain != nullptr ? *context.sidechain : audio;
        const float *keyLeft = key.getReadPointer(0), *keyRight = key.getReadPointer(1);
        for (int i = 0; i < numSamples; ++i) {
            const float over = gainToDb(std::max(std::abs(keyLeft[i]), std::abs(keyRight[i]))) - p[compressor::threshold];
            // A 6 dB soft knee around the threshold.
            const float bent = over <= -3.0f ? 0.0f : over >= 3.0f ? over : (over + 3.0f) * (over + 3.0f) / 12.0f;
            const float target = bent * slope;
            reduction += (target > reduction ? attack : release) * (target - reduction);
            const float gain = 1.0f + mix * (std::pow(10.0f, (makeup - reduction) * 0.05f) - 1.0f);
            left[i] *= gain;
            right[i] *= gain;
        }
        meter.add(mix * reduction);
    }
    PeakMeter* reductionMeter() override { return &meter; }

private:
    float coefficient(float ms) const { return 1.0f - std::exp(-1.0f / (ms * 0.001f * sampleRate)); }
    float sampleRate = 44100.0f, reduction = 0.0f;
    PeakMeter meter;
};

class Limiter final : public Effect {
public:
    void prepare(double rate) override { sampleRate = (float) rate; gain.prepare(rate); reset(); }
    void reset() override { envelope = 0.0f; }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        const auto& p = context.params;
        const float ceiling = dbToGain(p[limiter::ceiling]), input = dbToGain(p[limiter::gain]);
        const float release = std::exp(-1.0f / (p[limiter::release] * 0.001f * sampleRate));
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        float lowest = 1.0f;
        for (int i = 0; i < numSamples; ++i) {
            const float drive = gain.next(input);
            const float l = left[i] * drive, r = right[i] * drive;
            // Instant attack: the output never exceeds the ceiling, and no latency is added.
            envelope = std::max(std::max(std::abs(l), std::abs(r)), envelope * release);
            const float scale = envelope > ceiling ? ceiling / envelope : 1.0f;
            left[i] = l * scale;
            right[i] = r * scale;
            lowest = std::min(lowest, scale);
        }
        meter.add(-gainToDb(lowest));
    }
    PeakMeter* reductionMeter() override { return &meter; }

private:
    float sampleRate = 44100.0f, envelope = 0.0f;
    Smoothed gain;
    PeakMeter meter;
};

class Gate final : public Effect {
public:
    void prepare(double rate) override { sampleRate = (float) rate; reset(); }
    void reset() override { gain = 1.0f; held = 0; open = true; }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        const auto& p = context.params;
        const float opens = dbToGain(p[gate::threshold]), closes = opens * 0.7f; // 3 dB lower, so that it does not flutter
        const float floor = dbToGain(-p[gate::range]);
        const float attack = coefficient(p[gate::attack]), release = coefficient(p[gate::release]);
        const int hold = (int) (p[gate::hold] * 0.001f * sampleRate);
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        float lowest = 1.0f;
        for (int i = 0; i < numSamples; ++i) {
            const float level = std::max(std::abs(left[i]), std::abs(right[i]));
            if (level >= (open ? closes : opens)) {
                open = true;
                held = hold;
            } else if (held > 0) {
                --held;
            } else {
                open = false;
            }
            const float target = open ? 1.0f : floor;
            gain += (target > gain ? attack : release) * (target - gain);
            left[i] *= gain;
            right[i] *= gain;
            lowest = std::min(lowest, gain);
        }
        meter.add(-gainToDb(lowest));
    }
    PeakMeter* reductionMeter() override { return &meter; }

private:
    float coefficient(float ms) const { return 1.0f - std::exp(-1.0f / (ms * 0.001f * sampleRate)); }
    float sampleRate = 44100.0f, gain = 1.0f;
    int held = 0;
    bool open = true;
    PeakMeter meter;
};

} // namespace

std::unique_ptr<Effect> createGate() { return std::make_unique<Gate>(); }
std::unique_ptr<Effect> createCompressor() { return std::make_unique<Compressor>(); }
std::unique_ptr<Effect> createLimiter() { return std::make_unique<Limiter>(); }

} // namespace sonarium
