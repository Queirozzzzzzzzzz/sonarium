#pragma once

#include "audio/Processors.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace sonarium {

/** The sine of a phase in cycles, for phases up to a few thousand. Errors are below -105 dB, and it takes a
    fraction of the time of std::sin. */
inline float sineOf(float cycles) {
    float x = cycles - (float) (int) (cycles + (cycles >= 0.0f ? 0.5f : -0.5f)); // -0.5 to 0.5
    x = x > 0.25f ? 0.5f - x : x < -0.25f ? -0.5f - x : x;
    const float y = x * 6.28318531f, z = y * y;
    return y * (1.0f + z * (-1.6666667e-1f + z * (8.3333310e-3f + z * (-1.9840874e-4f + z * 2.7525562e-6f))));
}

/** Attack, decay, sustain, release with exponential decay stages. Times in milliseconds. */
class Envelope {
public:
    void setSampleRate(double rate) {
        sampleRate = (float) rate;
        cutFactor = factor(8.0f);
    }
    void set(float attack, float decay, float sustain, float release) {
        attackStep = 1.0f / std::max(1.0f, attack * 0.001f * sampleRate);
        decayFactor = factor(decay);
        releaseFactor = factor(release);
        sustainLevel = sustain;
    }
    void start() { stage = Stage::attack; }
    void stop() { if (stage != Stage::idle && stage != Stage::cut) stage = Stage::release; }
    /** Ends quickly, whatever the release is. */
    void cut() { if (stage != Stage::idle) stage = Stage::cut; }
    void kill() { stage = Stage::idle; level = 0.0f; }
    bool active() const { return stage != Stage::idle; }
    bool releasing() const { return stage == Stage::release || stage == Stage::cut; }
    float value() const { return level; }

    float next() {
        switch (stage) {
            case Stage::attack:
                level += attackStep;
                if (level >= 1.0f) { level = 1.0f; stage = Stage::decay; }
                break;
            case Stage::decay: level = sustainLevel + (level - sustainLevel) * decayFactor; break;
            case Stage::release:
            case Stage::cut:
                level *= stage == Stage::cut ? cutFactor : releaseFactor;
                if (level < 1.0e-4f) kill();
                break;
            case Stage::idle: break;
        }
        return level;
    }

private:
    enum class Stage { idle, attack, decay, release, cut };
    // The time is what the stage takes to fall by 60 dB.
    float factor(float ms) const { return std::exp(-6.9f / std::max(1.0f, ms * 0.001f * sampleRate)); }

    Stage stage = Stage::idle;
    float level = 0.0f, attackStep = 1.0f, decayFactor = 0.0f, releaseFactor = 0.0f, cutFactor = 0.0f, sustainLevel = 1.0f, sampleRate = 44100.0f;
};

/** Moves from one key to the next in a fixed time. In semitones from the key that is reached in the end. */
class Slide {
public:
    void start(float from, float samples) {
        offset = samples >= 1.0f ? from : 0.0f;
        step = samples >= 1.0f ? std::abs(from) / samples : 0.0f;
    }
    float value() const { return offset; }
    void advance(int samples) {
        const float distance = step * (float) samples;
        offset = std::abs(offset) <= distance ? 0.0f : offset - std::copysign(distance, offset);
    }

private:
    float offset = 0.0f, step = 0.0f;
};

/** A polyphonic instrument: splits blocks at note events and assigns voices.

    `VoiceType` provides `active()`, `level()`, `start(key, velocity)`, `stop()`, `cut()`, `kill()`, `tag` and `age`;
    with a `Slide` called `slide` it can also play one note at a time and glide. */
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
            event.cut ? cutNotes() : event.on ? noteOn(event) : noteOff(event.tag);
        }
        if (position < numSamples)
            renderVoices(output, position, numSamples - position, context);
    }

    void stopNotes(bool immediately) override {
        numHeld = 0;
        lastKey = -1;
        for (auto& v : voices)
            immediately ? v.kill() : v.stop();
    }

protected:
    virtual void beginBlock(const ProcessContext&) = 0;
    virtual void renderVoices(juce::AudioBuffer<float>&, int start, int count, const ProcessContext&) = 0;
    /** How notes follow each other: `one` keeps a single voice, which overlapping notes take over without
        a new attack. Call from beginBlock. */
    void setPlaying(bool one, float slideSamples) {
        if (one != std::exchange(mono, one))
            numHeld = 0;
        glide = slideSamples;
    }
    /** Notes that ignore their end, such as one-shot samples. */
    virtual bool holdsNotes() const { return true; }

    std::array<VoiceType, numVoices> voices;

private:
    static constexpr bool slides = requires(VoiceType& v) { v.slide; };

    void cutNotes() {
        numHeld = 0;
        for (auto& v : voices)
            v.cut();
    }
    void noteOn(const NoteEvent& event) {
        if constexpr (slides)
            if (mono) {
                noteOnMono(event);
                return;
            }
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
        if constexpr (slides) {
            chosen->slide.start(lastKey >= 0 ? (float) (lastKey - event.key) : 0.0f, glide);
            lastKey = event.key;
        }
    }
    void noteOff(int tag) {
        if constexpr (slides)
            if (mono) {
                noteOffMono(tag);
                return;
            }
        stopTag(tag);
    }
    void stopTag(int tag) {
        if (holdsNotes())
            for (auto& v : voices)
                if (v.active() && v.tag == tag)
                    v.stop();
    }

    /** Lets the only voice move on to another note without starting again. */
    void moveTo(int key, int tag) {
        auto& v = voices[single];
        v.slide.start((float) v.key + v.slide.value() - (float) key, glide);
        v.key = lastKey = key;
        v.tag = tag;
    }
    void noteOnMono(const NoteEvent& event) {
        const bool overlaps = numHeld > 0 && voices[single].active();
        if (numHeld == (int) held.size()) {
            std::move(held.begin() + 1, held.end(), held.begin());
            --numHeld;
        }
        held[(size_t) numHeld++] = { event.key, event.tag };
        if (overlaps) {
            moveTo(event.key, event.tag);
            return;
        }
        // A synthesizer starts again where its sound is; a sample has to fade out while the next one starts
        for (size_t i = 0; i < voices.size(); ++i)
            if (i != single || VoiceType::startsFromSilence)
                voices[i].stop();
        if (VoiceType::startsFromSilence)
            single = (single + 1) % voices.size();
        auto& v = voices[single];
        v.tag = event.tag;
        v.start(event.key, event.velocity);
        v.slide.start(lastKey >= 0 ? (float) (lastKey - event.key) : 0.0f, glide);
        lastKey = event.key;
    }
    void noteOffMono(int tag) {
        const auto end = std::remove_if(held.begin(), held.begin() + numHeld, [tag](const Held& h) { return h.tag == tag; });
        numHeld = (int) (end - held.begin());
        if (voices[single].tag == tag && numHeld > 0) // back to the key that is still down
            moveTo(held[(size_t) numHeld - 1].key, held[(size_t) numHeld - 1].tag);
        stopTag(tag);
    }

    struct Held { int key = 0, tag = 0; };
    std::array<Held, 16> held; // the keys that are down, the latest at the end
    int numHeld = 0, lastKey = -1;
    size_t single = 0; // the voice in use when there is only one
    bool mono = false;
    float glide = 0.0f;
    juce::uint32 counter = 0;
};

} // namespace sonarium
