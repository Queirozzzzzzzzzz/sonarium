#pragma once

#include "core/Model.h"

namespace sonarium {

/** Musical transformations of a group of notes, used by the command `notes.transform`. */
struct NoteTools {
    static const juce::StringArray& actions();
    struct Options {
        int grid = ticksPerStep; // for chop and arpeggiate
        float amount = 0.5f;     // for strum, humanizeTiming and humanizeVelocity
        int seed = 0;            // for the humanizing actions
    };
    /** Changes the notes in place. Notes that are added have the id 0. */
    static juce::Result apply(const juce::String& action, NoteList& notes, const Options&);
};

} // namespace sonarium
