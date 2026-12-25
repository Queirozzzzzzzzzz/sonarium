#pragma once

#include <juce_core/juce_core.h>

#include <cmath>
#include <cstdint>

namespace sonarium {

/** Unique within a project and never reused. 0 means "none". */
using Id = int;

/** Musical time is counted in integer ticks. */
constexpr int ticksPerBeat = 960;
constexpr int stepsPerBeat = 4;
constexpr int ticksPerStep = ticksPerBeat / stepsPerBeat;
constexpr int maxTick = 1 << 28; // the end of the longest song
constexpr int maxPatternSteps = 1024, maxPatternTicks = maxPatternSteps * ticksPerStep;

constexpr float silenceDb = -100.0f;

inline float dbToGain(float db) { return db <= silenceDb ? 0.0f : std::pow(10.0f, db * 0.05f); }
inline float gainToDb(float gain) { return gain <= 1.0e-5f ? silenceDb : 20.0f * std::log10(gain); }

inline juce::String formatDb(float gain) {
    const auto db = gainToDb(gain);
    return db <= silenceDb ? juce::String("-inf dB") : juce::String(db, 1) + " dB";
}

inline bool isBlackKey(int key) {
    switch (((key % 12) + 12) % 12) { case 1: case 3: case 6: case 8: case 10: return true; default: return false; }
}

/** FL Studio numbering: MIDI key 60 is C5. */
inline juce::String keyName(int key) {
    static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String(names[((key % 12) + 12) % 12]) + juce::String(key / 12);
}

inline double keyToHz(double key) { return 440.0 * std::pow(2.0, (key - 69.0) / 12.0); }

/** "bar:beat:tick", all counted from 1 except the ticks. */
inline juce::String formatPosition(double ticks, int beatsPerBar) {
    const auto t = (juce::int64) juce::jmax(0.0, ticks);
    const auto beat = t / ticksPerBeat;
    return juce::String(beat / beatsPerBar + 1).paddedLeft('0', 3) + ":" + juce::String(beat % beatsPerBar + 1)
         + ":" + juce::String((t % ticksPerBeat) / 10).paddedLeft('0', 2);
}

} // namespace sonarium
