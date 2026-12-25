#pragma once

#include "audio/SampleData.h"

#include <atomic>
#include <compare>

namespace sonarium {

/** How a clip plays its file. Prepared ahead of playback, so that the audio thread only reads. */
struct SampleVariant {
    double speed = 1.0;  // 2 plays in half the time
    double pitch = 0.0;  // semitones, independent of the speed
    bool reverse = false;

    bool original() const { return *this == SampleVariant(); }
    auto operator<=>(const SampleVariant&) const = default;
};

/** Makes a new sample that lasts `source.seconds() / speed`. Returns nullptr when cancelled. */
SamplePtr makeVariant(const SampleData& source, const SampleVariant&, const std::atomic<bool>* cancelled = nullptr);

/** The tempo of a loop: from a name such as "Drums 128bpm", or by assuming a whole number of beats. */
double guessTempo(double seconds, const juce::String& name);

} // namespace sonarium
