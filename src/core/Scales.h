#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace sonarium {

/** Semitones above the root. */
struct NamedIntervals { const char* name; std::vector<int> intervals; };

const std::vector<NamedIntervals>& chordTypes(); // the first is a single note
const std::vector<NamedIntervals>& scaleTypes(); // the first has all twelve keys
const NamedIntervals* findScale(const juce::String& name);

bool isInScale(int key, int root, const NamedIntervals&);
/** The nearest key of the scale; the lower one if two are equally near. */
int nearestInScale(int key, int root, const NamedIntervals&);

} // namespace sonarium
