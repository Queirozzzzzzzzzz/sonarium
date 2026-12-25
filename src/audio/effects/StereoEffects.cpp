#include "audio/effects/Effects.h"
#include "audio/effects/EffectSupport.h"

/** Stereo tool, phaser and lo-fi. */
namespace sonarium {
namespace {

class StereoTool final : public Effect {
public:
    void prepare(double rate) override {
        sampleRate = rate;
        gain.prepare(rate);
        width.prepare(rate);
        reset();
    }
    void reset() override { low.reset(); }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        const auto& p = context.params;
        const float loudness = dbToGain(p[stereo::gain]), monoBelow = p[stereo::monoBelow];
        const bool swap = p[stereo::swap] > 0.5f, narrowsBass = monoBelow > 20.5f;
        const float polarity = p[stereo::invert] > 0.5f ? -1.0f : 1.0f;
        if (narrowsBass)
            low.set(Coefficients::makeHighPass(sampleRate, monoBelow));
        else
            low.reset();
        auto *left = audio.getWritePointer(0), *right = audio.getWritePointer(1);
        for (int i = 0; i < numSamples; ++i) {
            const float l = swap ? right[i] : left[i], r = (swap ? left[i] : right[i]) * polarity;
            float side = (l - r) * 0.5f * width.next(p[stereo::width]);
            const float mid = (l + r) * 0.5f, level = gain.next(loudness);
            if (narrowsBass)
                side = low.process(0, side);
            left[i] = (mid + side) * level;
            right[i] = (mid - side) * level;
        }
    }

private:
    double sampleRate = 44100.0;
    Smoothed gain, width;
    Biquad low; // on the difference of the sides
};

class Phaser final : public Effect {
public:
    void prepare(double rate) override { sampleRate = (float) rate; centre.prepare(rate); reset(); }
    void reset() override {
        for (auto& side : state) side.fill(0.0f);
        last[0] = last[1] = 0.0f;
    }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        const auto& p = context.params;
        constexpr int counts[] { 4, 6, 8, 12 };
        const int stages = counts[juce::jlimit(0, 3, juce::roundToInt(p[phaser::stages]))];
        const float mix = p[phaser::mix] * 0.5f, feedback = p[phaser::feedback]; // equal parts cancel most
        for (int i = 0; i < numSamples; ++i) {
            const float base = centre.next(p[phaser::centre]);
            if (i % 16 == 0) {
                for (int c = 0; c < 2; ++c) {
                    const float lfo = std::sin(juce::MathConstants<float>::twoPi * (phase + (c == 1 ? 0.5f * p[phaser::spread] : 0.0f)));
                    const float hz = juce::jlimit(20.0f, sampleRate * 0.45f, base * std::pow(2.0f, lfo * 2.0f * p[phaser::depth]));
                    const float g = std::tan(juce::MathConstants<float>::pi * hz / sampleRate);
                    turn[c] = (g - 1.0f) / (g + 1.0f);
                }
                phase += 16.0f * p[phaser::rate] / sampleRate;
                phase -= std::floor(phase);
            }
            for (int c = 0; c < 2; ++c) {
                auto& x = audio.getWritePointer(c)[i];
                float y = x + last[c] * feedback;
                for (int n = 0; n < stages; ++n) { // first order all-pass filters
                    auto& s = state[(size_t) c][(size_t) n];
                    const float out = turn[c] * y + s;
                    s = y - turn[c] * out;
                    y = out;
                }
                last[c] = y;
                x += mix * (y - x);
            }
        }
    }

private:
    float sampleRate = 44100.0f, phase = 0.0f, turn[2] {}, last[2] {};
    std::array<std::array<float, 12>, 2> state {};
    Smoothed centre;
};

class LoFi final : public Effect {
public:
    void prepare(double rate) override { sampleRate = (float) rate; reset(); }
    void reset() override { held[0] = held[1] = 0.0f; since = 1.0f; }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        const auto& p = context.params;
        const float steps = std::pow(2.0f, p[lofi::bits] - 1.0f), mix = p[lofi::mix], drive = dbToGain(p[lofi::drive]);
        const float advance = std::min(1.0f, p[lofi::rate] / sampleRate);
        for (int i = 0; i < numSamples; ++i) {
            since += advance;
            const bool takes = since >= 1.0f;
            if (takes)
                since -= std::floor(since);
            for (int c = 0; c < 2; ++c) {
                auto& x = audio.getWritePointer(c)[i];
                if (takes)
                    held[c] = std::round(std::clamp(x * drive, -1.0f, 1.0f) * steps) / steps;
                x += mix * (held[c] - x);
            }
        }
    }

private:
    float sampleRate = 44100.0f, held[2] {}, since = 1.0f;
};

} // namespace

std::unique_ptr<Effect> createStereoTool() { return std::make_unique<StereoTool>(); }
std::unique_ptr<Effect> createPhaser() { return std::make_unique<Phaser>(); }
std::unique_ptr<Effect> createLoFi() { return std::make_unique<LoFi>(); }

} // namespace sonarium
