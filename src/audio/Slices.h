#pragma once

#include "audio/SampleData.h"

#include <array>
#include <span>

namespace sonarium {

constexpr int maxSlices = 64;
constexpr int firstSliceKey = 60; // C5; the keys above play the following slices

/** Finds hits in a file. Slow; runs when the file is loaded. */
std::vector<SampleData::Onset> findOnsets(const juce::AudioBuffer<float>&, double sampleRate);

struct SliceList {
    std::array<int, maxSlices + 1> starts {}; // the last entry is the end of the file
    int count = 0;
};
/** Where the slicer cuts a file, for a device's parameters. Safe on the audio thread. */
SliceList slicesFor(const SampleData&, std::span<const float> params) noexcept;

} // namespace sonarium
