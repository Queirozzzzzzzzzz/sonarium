#pragma once

#include "core/Model.h"

namespace sonarium {

/** Short text forms for music, so that scripts and agents need few words for many notes.
    The grammar is described in docs/AI_COMPOSITION.md. Errors name the bar and the word that is wrong. */
namespace Notation {

/** "C", "F#" or "Bb" as 0 to 11, or -1. */
int pitchClass(const juce::String& name);
/** Names that pitchClass understands, for lists of choices. */
const juce::StringArray& pitchNames();
/** "D5" as a MIDI key, C5 being 60, or -1. */
int keyFromName(const juce::String& name);

struct Writer {
    int barTicks = 4 * ticksPerBeat;
    int key = 60;                    // steps only
    float velocity = 0.8f;
    double stepLength = ticksPerStep; // how long the notes of steps last
    double position = 0.0;           // moves on while reading; not rounded, so that triplets do not drift
    double nudge = 0.0;              // part of the position that only moves the feel; bar lines ignore it
    NoteList notes;                  // ids are 0

    /** "D5:4 F#5:2@0.9 r:2 | D4+F#4+A4:16": keys, lengths in steps, rests, chords and checked bar lines. */
    juce::Result readNotes(const juce::String& text);
    /** "x..x..X.|o.3.x...": one character per step. */
    juce::Result readSteps(const juce::String& text);

private:
    juce::Result fail(const juce::String& message) const;
    juce::Result checkBar() const;
};

struct BarRange { int first = 0, count = 1; }; // the first bar is 0
/** "1-8 17 21-24": bars counted from 1, both ends included. */
juce::Result readBars(const juce::String& text, std::vector<BarRange>&);

struct CurvePoint { double bar = 0.0; float value = 0.0f, bend = 0.0f; }; // the first bar is 0
/** "1:300 9:6000^0.4 17.5:300": bar, value and an optional bend towards the next point. */
juce::Result readCurve(const juce::String& text, std::vector<CurvePoint>&);

} // namespace Notation
} // namespace sonarium
