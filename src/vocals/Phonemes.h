#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace sonarium {

/** How English words are spoken, in ARPAbet: "legacy" is "L EH1 G AH0 S IY0". The digit behind a vowel is its stress.
    Another language needs a dictionary of its own here and a prefix that its engine understands. */
namespace Phonemes {

/** From the built-in CMU dictionary; upper and lower case and punctuation do not matter. Empty if the word is unknown. */
juce::StringArray lookUp(const juce::String& word);
/** Reads "L EH1 G AH0 S IY0". Empty if something in it is not a sound, or there is no vowel. */
juce::StringArray parse(const juce::String& arpabet);
bool isVowel(const juce::String& phoneme);
int countVowels(const juce::StringArray&);
/** Divides a pronunciation, one vowel to each part, by what can begin an English syllable. S goes to the part before if T, P
    or K follows: sung as dy-na-sties, "dynasties" is hard to recognise. */
std::vector<juce::StringArray> syllables(const juce::StringArray&);
/** Divides a written word into this many parts, roughly where its syllables meet. Only for show. */
juce::StringArray splitSpelling(const juce::String& word, int parts);
/** The form that Kokoro reads. Weak words such as "the" are not stressed. */
juce::String toIpa(const juce::StringArray&, bool weak);
bool isWeak(const juce::String& word);
/** Lower case, without anything but letters and apostrophes. */
juce::String plain(const juce::String& word);

} // namespace Phonemes
} // namespace sonarium
