#pragma once

#include <juce_core/juce_core.h>

namespace sonarium {

/** What this computer can calculate with. */
struct Hardware {
    juce::String processor;
    int threads = 4;                     // that a job should use
    juce::int64 memory = 0, freeMemory = 0;
    juce::String graphics;               // the card with the most memory; empty for none
    bool nvidia = false;
    bool sharedMemory = false;           // a graphics unit in the processor, which uses the ordinary memory
    juce::int64 videoMemory = 0;         // what a job can use of it

    static Hardware detect();
};

} // namespace sonarium
