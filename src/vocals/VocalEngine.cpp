#include "vocals/VocalEngine.h"

#include "vocals/Phonemes.h"

namespace sonarium {

const VocalVoice* VocalEngine::findVoice(const juce::String& voice) const {
    for (const auto& v : voices)
        if (v.id == voice)
            return &v;
    return nullptr;
}

const std::vector<VocalEngine>& vocalEngines() {
    using enum VocalDelivery;
    // The preset voices of Kokoro. SoulX-Singer takes on the voice of a line that Kokoro speaks.
    static const std::vector<VocalVoice> voices {
        { "am_michael", "Michael (American man)" }, { "am_fenrir", "Fenrir (American man)" }, { "am_puck", "Puck (American man)" }, { "am_onyx", "Onyx (American man)" },
        { "am_adam", "Adam (American man)" }, { "am_echo", "Echo (American man)" }, { "am_eric", "Eric (American man)" }, { "am_liam", "Liam (American man)" },
        { "bm_george", "George (British man)" }, { "bm_fable", "Fable (British man)" }, { "bm_lewis", "Lewis (British man)" }, { "bm_daniel", "Daniel (British man)" },
        { "af_heart", "Heart (American woman)" }, { "af_bella", "Bella (American woman)" }, { "af_nicole", "Nicole (American woman)" }, { "af_sarah", "Sarah (American woman)" },
        { "af_kore", "Kore (American woman)" }, { "af_nova", "Nova (American woman)" }, { "bf_emma", "Emma (British woman)" }, { "bf_isabella", "Isabella (British woman)" } };
    static const std::vector<VocalEngine> all {
        { "soulx", "SoulX-Singer", "Sings and raps on the beat, with the pitch of the notes or of speech", { rap, sung }, voices },
        { "kokoro", "Kokoro", "Speech fitted to the beat. Fast and clear; does not sing", { rap, spoken }, voices } };
    return all;
}

const VocalEngine* findVocalEngine(const juce::String& id) {
    for (const auto& e : vocalEngines())
        if (e.id == id)
            return &e;
    return nullptr;
}

const juce::StringArray& deliveryNames() {
    static const juce::StringArray names { "rap", "sung", "spoken" };
    return names;
}

namespace Vocals {

std::vector<Word> words(const VocalPhrase& phrase) {
    std::vector<Word> result;
    juce::String given;
    const auto finish = [&] {
        if (! result.empty())
            result.back().phonemes = given.isNotEmpty() ? Phonemes::parse(given) : Phonemes::lookUp(result.back().text);
    };
    for (int i = 0; i < (int) phrase.syllables.size(); ++i) {
        const auto& s = phrase.syllables[(size_t) i];
        if (s.joined && ! result.empty()) {
            result.back().text << s.text;
            ++result.back().count;
            continue;
        }
        finish();
        given = s.phonemes;
        result.push_back({ s.text, {}, i, 1 });
    }
    finish();
    return result;
}

juce::StringArray unknownWords(const VocalPhrase& phrase) {
    juce::StringArray result;
    for (const auto& w : words(phrase))
        if (w.phonemes.isEmpty())
            result.addIfNotAlreadyThere(Phonemes::plain(w.text).isEmpty() ? w.text : Phonemes::plain(w.text));
    return result;
}

juce::String fingerprint(const Project& p, const VocalTrack& v, const VocalPhrase& phrase) {
    juce::String all;
    all << v.engine << "|" << v.voice << "|" << (int) v.delivery << "|" << v.transpose << "|" << juce::String(phrase.expression, 3) << "|" << phrase.seed
        << "|" << juce::String(p.bpm, 4) << "|" << phrase.text();
    for (const auto& s : phrase.syllables)
        all << "|" << s.start << " " << s.length << " " << s.key << " " << s.phonemes;
    return juce::String::toHexString(all.hashCode64()).paddedLeft('0', 16);
}

State stateOf(const Project& p, const VocalTrack& v, const VocalPhrase& phrase) {
    if (phrase.clip == 0 || p.findClip(phrase.clip) == nullptr)
        return State::empty;
    return phrase.take == fingerprint(p, v, phrase) ? State::current : State::outdated;
}

} // namespace Vocals
} // namespace sonarium
