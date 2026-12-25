#include "audio/effects/Effects.h"
#include "audio/effects/EffectSupport.h"

/** Reverb, delay and chorus. Reverb and chorus build on JUCE's implementations. */
namespace sonarium {
namespace {

class ReverbEffect final : public Effect {
public:
    void prepare(double rate) override {
        sampleRate = rate;
        engine.setSampleRate(rate);
        preDelay.prepare((int) (0.21 * rate));
        wet.setSize(2, maxBlockSize);
        mix.prepare(rate);
        reset();
    }
    void reset() override { engine.reset(); preDelay.reset(); lowCut.reset(); }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        const auto& p = context.params;
        juce::Reverb::Parameters settings;
        settings.roomSize = p[reverb::size];
        settings.damping = p[reverb::damping];
        settings.width = p[reverb::width];
        settings.wetLevel = 1.0f;
        settings.dryLevel = 0.0f;
        engine.setParameters(settings);
        lowCut.set(Coefficients::makeHighPass(sampleRate, p[reverb::lowCut]));

        const float delay = p[reverb::preDelay] * 0.001f * (float) sampleRate;
        for (int i = 0; i < numSamples; ++i) {
            preDelay.push(audio.getSample(0, i), audio.getSample(1, i));
            wet.setSample(0, i, preDelay.read(0, delay));
            wet.setSample(1, i, preDelay.read(1, delay));
        }
        engine.processStereo(wet.getWritePointer(0), wet.getWritePointer(1), numSamples);
        lowCut.process(wet, numSamples);
        for (int i = 0; i < numSamples; ++i) {
            const float m = mix.next(p[reverb::mix]);
            for (int c = 0; c < 2; ++c) {
                auto& x = audio.getWritePointer(c)[i];
                x += m * (wet.getSample(c, i) - x);
            }
        }
    }

private:
    double sampleRate = 44100.0;
    juce::Reverb engine;
    DelayBuffer preDelay;
    Biquad lowCut;
    Smoothed mix;
    juce::AudioBuffer<float> wet;
};

class DelayEffect final : public Effect {
public:
    void prepare(double rate) override {
        sampleRate = (float) rate;
        buffer.prepare((int) (6.1 * rate)); // half a note at 20 BPM
        time.prepare(rate);
        reset();
    }
    void reset() override { buffer.reset(); damped[0] = damped[1] = 0.0f; }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        static constexpr float beats[] = { 0.125f, 0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
        const auto& p = context.params;
        const float seconds = p[delay::sync] >= 0.5f ? beats[juce::roundToInt(p[delay::division])] * 60.0f / (float) context.bpm
                                                     : p[delay::time] * 0.001f;
        const float target = juce::jlimit(1.0f, 6.0f * sampleRate, seconds * sampleRate);
        const float feedback = p[delay::feedback], mix = p[delay::mix];
        const bool pingPong = p[delay::pingPong] >= 0.5f;
        const float smoothing = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * p[delay::highCut] / sampleRate);
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < numSamples; ++i) {
            const float samples = time.next(target) - 1.0f; // read before this sample is pushed
            damped[0] += smoothing * (buffer.read(0, samples) - damped[0]);
            damped[1] += smoothing * (buffer.read(1, samples) - damped[1]);
            if (pingPong)
                buffer.push(0.5f * (left[i] + right[i]) + feedback * damped[1], feedback * damped[0]);
            else
                buffer.push(left[i] + feedback * damped[0], right[i] + feedback * damped[1]);
            left[i] += mix * damped[0];
            right[i] += mix * damped[1];
        }
    }

private:
    float sampleRate = 44100.0f, damped[2] {};
    DelayBuffer buffer;
    Smoothed time;
};

class ChorusEffect final : public Effect {
public:
    void prepare(double rate) override { engine.prepare({ rate, (juce::uint32) maxBlockSize, 2 }); }
    void reset() override { engine.reset(); }

    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override {
        const auto& p = context.params;
        engine.setRate(p[chorus::rate]);
        engine.setDepth(p[chorus::depth]);
        engine.setCentreDelay(p[chorus::centre]);
        engine.setFeedback(p[chorus::feedback]);
        engine.setMix(p[chorus::mix]);
        auto block = juce::dsp::AudioBlock<float>(audio).getSubBlock(0, (size_t) numSamples);
        engine.process(juce::dsp::ProcessContextReplacing<float>(block));
    }

private:
    juce::dsp::Chorus<float> engine;
};

} // namespace

std::unique_ptr<Effect> createReverb() { return std::make_unique<ReverbEffect>(); }
std::unique_ptr<Effect> createDelay() { return std::make_unique<DelayEffect>(); }
std::unique_ptr<Effect> createChorus() { return std::make_unique<ChorusEffect>(); }

} // namespace sonarium
