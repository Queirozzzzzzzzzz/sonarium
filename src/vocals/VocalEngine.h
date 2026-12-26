#pragma once

#include "core/Model.h"

namespace sonarium {

struct VocalVoice {
    juce::String id, name;
};

/** What makes vocals. A project names the engine and voice; which file and processor do the work is decided when rendering. */
struct VocalEngine {
    juce::String id, name, description;
    std::vector<VocalDelivery> deliveries;
    std::vector<VocalVoice> voices;

    const VocalVoice* findVoice(const juce::String& voice) const;
};

/** The first one is the default. */
const std::vector<VocalEngine>& vocalEngines();
const VocalEngine* findVocalEngine(const juce::String& id);

/** "rap", "sung" and "spoken", in the order of VocalDelivery. */
const juce::StringArray& deliveryNames();

/** Reading phrases, for engines, commands and the interface alike. */
namespace Vocals {

struct Word {
    juce::String text;           // as written
    juce::StringArray phonemes;  // empty if nobody knows how to say it
    int first = 0, count = 1;    // its syllables in the phrase
};
std::vector<Word> words(const VocalPhrase&);
juce::StringArray unknownWords(const VocalPhrase&);

/** Changes whenever the phrase would sound different. The place in the song and the computer do not count. */
juce::String fingerprint(const Project&, const VocalTrack&, const VocalPhrase&);

enum class State { empty, outdated, current };
/** Whether the phrase has audio on the playlist, made from what it is now. */
State stateOf(const Project&, const VocalTrack&, const VocalPhrase&);

} // namespace Vocals
} // namespace sonarium
