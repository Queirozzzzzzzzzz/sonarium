#pragma once

#include "audio/Processors.h"

#include <array>
#include <cmath>

namespace sonarium {

/** Attack, decay, sustain, release with exponential decay stages. Times in milliseconds. */
class Envelope {
public:
    void setSampleRate(double rate) { sampleRate = (float) rate; }
    void set(float attack, float decay, float sustain, float release) {
        attackStep = 1.0f / std::max(1.0f, attack * 0.001f * sampleRate);
        decayFactor = factor(decay);
        releaseFactor = factor(release);
        sustainLevel = sustain;
    }
    void start() { stage = Stage::attack; }
    void stop() { if (stage != Stage::idle) stage = Stage::release; }
    void kill() { stage = Stage::idle; level = 0.0f; }
    bool active() const { return stage != Stage::idle; }
    bool releasing() const { return stage == Stage::release; }
    float value() const { return level; }

    float next() {
        switch (stage) {
            case Stage::attack:
                level += attackStep;
                if (level >= 1.0f) { level = 1.0f; stage = Stage::decay; }
                break;
            case Stage::decay: level = sustainLevel + (level - sustainLevel) * decayFactor; break;
            case Stage::release:
                level *= releaseFactor;
                if (level < 1.0e-4f) kill();
                break;
            case Stage::idle: break;
        }
        return level;
    }

private:
    enum class Stage { idle, attack, decay, release };
    // The time is what the stage takes to fall by 60 dB.
    float factor(float ms) const { return std::exp(-6.9f / std::max(1.0f, ms * 0.001f * sampleRate)); }

    Stage stage = Stage::idle;
    float level = 0.0f, attackStep = 1.0f, decayFactor = 0.0f, releaseFactor = 0.0f, sustainLevel = 1.0f, sampleRate = 44100.0f;
};

/** A polyphonic instrument: splits blocks at note events and assigns voices.

    `VoiceType` provides `active()`, `level()`, `start(key, velocity)`, `stop()`, `kill()`, `tag` and `age`. */
template <typename VoiceType, int numVoices>
class VoicedInstrument : public Instrument {
public:
    void process(juce::AudioBuffer<float>& output, int numSamples, std::span<const NoteEvent> events, const ProcessContext& context) final {
        beginBlock(context);
        int position = 0;
        for (const auto& event : events) {
            if (event.offset > position) {
                renderVoices(output, position, event.offset - position, context);
                position = event.offset;
            }
            event.on ? noteOn(event) : noteOff(event.tag);
        }
        if (position < numSamples)
            renderVoices(output, position, numSamples - position, context);
    }

    void stopNotes(bool immediately) override {
        for (auto& v : voices)
            immediately ? v.kill() : v.stop();
    }

protected:
    virtual void beginBlock(const ProcessContext&) = 0;
    virtual void renderVoices(juce::AudioBuffer<float>&, int start, int count, const ProcessContext&) = 0;
    /** Notes that ignore their end, such as one-shot samples. */
    virtual bool holdsNotes() const { return true; }

    std::array<VoiceType, numVoices> voices;

private:
    void noteOn(const NoteEvent& event) {
        auto* chosen = &voices[0];
        for (auto& v : voices) {
            if (! v.active()) { chosen = &v; break; }
            // Otherwise take the quietest, preferring older voices.
            if (v.level() < chosen->level() || (v.level() == chosen->level() && v.age < chosen->age))
                chosen = &v;
        }
        chosen->tag = event.tag;
        chosen->age = ++counter;
        chosen->start(event.key, event.velocity);
    }
    void noteOff(int tag) {
        if (holdsNotes())
            for (auto& v : voices)
                if (v.active() && v.tag == tag)
                    v.stop();
    }

    juce::uint32 counter = 0;
};

} // namespace sonarium
