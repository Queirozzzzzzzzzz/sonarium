#pragma once

#include "shared/Units.h"

namespace sonarium {

/** Maps song ticks to samples while playing.

    Positions derive from an anchor instead of being accumulated, so they do not drift. An integer
    cursor hands out every tick exactly once, whatever the tempo or block size does. */
class Timeline {
public:
    /** Continues from `tick` at the next sample. */
    void locate(double tick) {
        anchor = tick;
        sample = 0;
        cursor = (int) std::ceil(tick - 1.0e-6);
    }

    void setSamplesPerTick(double value) {
        if (value == samplesPerTick)
            return;
        anchor = position();
        sample = 0;
        samplesPerTick = value;
    }

    double position() const { return anchor + (double) sample / samplesPerTick; }
    int nextTick() const { return cursor; }

    /** Samples from now until `tick` sounds; may be negative. */
    juce::int64 samplesUntil(int tick) const { return indexOf(tick) - sample; }

    /** Moves on by `count` samples and returns the ticks that fall into them as [first, last). */
    juce::Range<int> advance(int count, int limit) {
        const int first = cursor;
        cursor = std::max(cursor, std::min(limit, firstTickFrom(sample + count)));
        sample += count;
        return { first, cursor };
    }

    /** Jumps from `end` back to `start`, keeping the fraction of a sample by which `end` was missed. */
    void wrap(int start, int end) {
        const double overshoot = position() - end;
        anchor = start + overshoot;
        sample = 0;
        cursor = start;
    }

private:
    juce::int64 indexOf(int tick) const { return (juce::int64) std::floor((tick - anchor) * samplesPerTick + 1.0e-6); }
    int firstTickFrom(juce::int64 index) const {
        int tick = (int) std::ceil(anchor + (double) index / samplesPerTick);
        while (indexOf(tick - 1) >= index) --tick;
        while (indexOf(tick) < index) ++tick;
        return tick;
    }

    double anchor = 0.0, samplesPerTick = 22.96875; // 120 BPM at 44.1 kHz
    juce::int64 sample = 0;
    int cursor = 0;
};

} // namespace sonarium
