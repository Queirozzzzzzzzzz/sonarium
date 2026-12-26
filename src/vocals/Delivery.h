#pragma once

#include "core/Model.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace sonarium {

/** How a line is delivered: when each word sounds and how the voice moves. Pure calculations, without any model. */
namespace Delivery {

constexpr double lead = 0.12;   // seconds of a take before its first syllable
constexpr double tail = 0.25;   // and after its last one
constexpr double frame = 0.02;  // of pitch curves

/** A word with its place in the take, in seconds from its start. */
struct Slot {
    struct Note { double start = 0.0, end = 0.0; double key = 60.0; };
    juce::String text;           // with punctuation
    juce::StringArray phonemes;
    std::vector<Note> notes;     // one per syllable
    double start = 0.0, end = 0.0;
    bool onBeat = false;         // starts exactly on one
};
struct Plan {
    std::vector<Slot> words;
    double length = 0.0;
};
/** Follows tempo, swing and transposition. Fails if nobody knows how to say a word. */
juce::Result plan(const Project&, const VocalTrack&, const VocalPhrase&, Plan&);

/** Somebody speaking the words, not yet on the beat. */
struct Speech {
    std::vector<float> audio;
    double rate = 24000.0;
    std::vector<juce::Range<double>> words; // seconds; as many as there are words
};

/** Moves the words between two beats towards the times of speech, where "king" is longer than "the". Fast lines need it to be
    understood. Words on a beat and the first after a rest stay where they are, and the others move by `maxShift` at most. */
void loosen(Plan&, const Speech&);
constexpr double maxShift = 0.045;

/** The line as the model should perform it. Models swallow sounds in fast lines, so those are performed at a comfortable speed
    and `fit` tightens the result. Other lines stay as they are. */
Plan performance(Plan);
constexpr double comfortable = 5.5; // syllables per second

/** Hz for every frame, 0 where there is no voice. */
std::vector<float> pitchOf(const std::vector<float>& audio, double rate);

/** Which moment of the speech belongs to a moment of the take. */
class TimeMap {
public:
    TimeMap(const Speech&, const Plan&);
    double operator()(double takeSeconds) const;
private:
    std::vector<std::pair<double, double>> points;
};

/** The speech moved onto the beat, at its own pitch. */
std::vector<float> fit(const Speech&, const Plan&);

/** The pitch curve for rapping: the melody of speech, drawn towards the notes. */
std::vector<float> rapPitch(const Speech&, const Plan&, float expression);

/** By how many seconds the syllables sound after their notes, from the rises of the sound: 0 to 0.2, and 0 if that is unclear.
    A sung take can be late as a whole, depending on its seed. Only for lines whose notes are not much shorter than that. */
double lateness(const std::vector<float>& audio, double rate, const Plan&);

/** Everything sooner by this many seconds; the length stays. */
void advance(std::vector<float>& audio, double rate, double seconds);

/** Silences what a model adds between and after the words, such as an extra syllable at the end of a line. */
void keepWordsOnly(std::vector<float>& audio, double rate, const Plan&);

/** Makes a take ready for the playlist: 48 kHz, even loudness, no clicks at the ends. */
juce::AudioBuffer<float> finish(const std::vector<float>& audio, double rate);
constexpr double finishedRate = 48000.0;

} // namespace Delivery
} // namespace sonarium
