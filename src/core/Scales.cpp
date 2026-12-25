#include "core/Scales.h"

#include <algorithm>

namespace sonarium {

const std::vector<NamedIntervals>& chordTypes() {
    static const std::vector<NamedIntervals> types {
        { "Single note", { 0 } }, { "Major", { 0, 4, 7 } }, { "Minor", { 0, 3, 7 } }, { "Sus 2", { 0, 2, 7 } }, { "Sus 4", { 0, 5, 7 } },
        { "Diminished", { 0, 3, 6 } }, { "Augmented", { 0, 4, 8 } }, { "Major 7", { 0, 4, 7, 11 } }, { "Minor 7", { 0, 3, 7, 10 } }, { "Dominant 7", { 0, 4, 7, 10 } },
        { "Minor 9", { 0, 3, 7, 10, 14 } }, { "Major 9", { 0, 4, 7, 11, 14 } }, { "Add 9", { 0, 4, 7, 14 } }, { "Power", { 0, 7, 12 } }, { "Octave", { 0, 12 } },
    };
    return types;
}

const std::vector<NamedIntervals>& scaleTypes() {
    static const std::vector<NamedIntervals> types {
        { "None", { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } }, { "Major", { 0, 2, 4, 5, 7, 9, 11 } }, { "Minor", { 0, 2, 3, 5, 7, 8, 10 } },
        { "Harmonic minor", { 0, 2, 3, 5, 7, 8, 11 } }, { "Melodic minor", { 0, 2, 3, 5, 7, 9, 11 } }, { "Dorian", { 0, 2, 3, 5, 7, 9, 10 } },
        { "Phrygian", { 0, 1, 3, 5, 7, 8, 10 } }, { "Lydian", { 0, 2, 4, 6, 7, 9, 11 } }, { "Mixolydian", { 0, 2, 4, 5, 7, 9, 10 } },
        { "Major pentatonic", { 0, 2, 4, 7, 9 } }, { "Minor pentatonic", { 0, 3, 5, 7, 10 } }, { "Blues", { 0, 3, 5, 6, 7, 10 } },
        { "Phrygian dominant", { 0, 1, 4, 5, 7, 8, 10 } }, { "Double harmonic", { 0, 1, 4, 5, 7, 8, 11 } }, { "Hungarian minor", { 0, 2, 3, 6, 7, 8, 11 } },
    };
    return types;
}

const NamedIntervals* findScale(const juce::String& name) {
    for (const auto& s : scaleTypes())
        if (name.equalsIgnoreCase(s.name))
            return &s;
    return nullptr;
}

bool isInScale(int key, int root, const NamedIntervals& scale) {
    const int degree = (((key - root) % 12) + 12) % 12;
    return std::find(scale.intervals.begin(), scale.intervals.end(), degree) != scale.intervals.end();
}

int nearestInScale(int key, int root, const NamedIntervals& scale) {
    for (int distance = 0; distance < 12; ++distance)
        for (int candidate : { key - distance, key + distance })
            if (candidate >= 0 && candidate <= 127 && isInScale(candidate, root, scale))
                return candidate;
    return key;
}

} // namespace sonarium
