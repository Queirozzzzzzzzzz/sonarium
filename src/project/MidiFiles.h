#pragma once

#include "core/Model.h"

namespace sonarium {

/** Standard MIDI file import and export. */
namespace MidiFiles {

struct Track {
    juce::String name;
    NoteList notes; // ids are 0
};
struct Content {
    double bpm = 0.0; // 0 when the file has no tempo
    std::vector<Track> tracks;
    bool complete = true; // false if notes at impossible times were left out
};

juce::Result read(const juce::File&, Content&);

/** Writes one MIDI track per channel that has notes. */
juce::Result writePattern(const Project&, const Pattern&, const juce::File&);
/** Writes the arrangement, repeating patterns as the playlist does. */
juce::Result writeSong(const Project&, const juce::File&);

/** All notes of a channel in the arrangement, in song time. */
NoteList arrangedNotes(const Project&, Id channel);

} // namespace MidiFiles
} // namespace sonarium
