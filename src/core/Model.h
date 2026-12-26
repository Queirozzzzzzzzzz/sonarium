#pragma once

#include "core/DeviceTypes.h"
#include "shared/Cow.h"
#include "shared/Units.h"

#include <map>
#include <vector>

/** The project: plain values with no behaviour beyond lookups. Change it through commands
    (`commands/`), which validate and record undo steps in the `ProjectStore`. */
namespace sonarium {

struct Note {
    Id id = 0;
    int start = 0, length = ticksPerStep;
    int key = 60;
    float velocity = 0.8f;
    int end() const { return start + length; }
    bool operator==(const Note&) const = default;
};
using NoteList = std::vector<Note>;

struct Pattern {
    Id id = 0;
    juce::String name;
    juce::uint32 colour = 0;
    int steps = 16;
    std::map<Id, Cow<NoteList>> notes; // by channel; sorted by start, then key

    const NoteList& notesFor(Id channel) const;
    /** The loop length: `steps`, extended to the end of the bar that holds the last note. */
    int lengthInTicks(int beatsPerBar) const;
    bool operator==(const Pattern&) const = default;
};

/** An instance of an instrument or effect. `params` follows the order of its `DeviceType`. */
struct Device {
    Id id = 0;
    juce::String type;
    bool enabled = true;
    std::vector<float> params;
    Id sidechain = 0; // compressors: the mixer track whose level it follows; 0 for its own
    // Hosted plugins only (type "plugin").
    juce::String pluginId, pluginName, pluginState;

    bool isPlugin() const { return type == "plugin"; }
    bool hasSidechain() const { return type == "compressor"; }
    juce::String displayName() const;
    bool operator==(const Device&) const = default;
};

constexpr int maxCutGroup = 16;

struct Channel {
    Id id = 0;
    juce::String name;
    juce::uint32 colour = 0;
    Device instrument;
    Id sample = 0;
    float volume = 0.8f, pan = 0.0f, pitch = 0.0f; // pitch in semitones
    bool mute = false, solo = false;
    int cutGroup = 0; // a note silences the other notes of all channels in its group, like two hi-hats; 0 is none
    Id mixerTrack = 0;
    bool operator==(const Channel&) const = default;
};

/** An audio file used by samplers or audio clips. `path` is absolute, or "factory:<name>". */
struct Sample {
    Id id = 0;
    juce::String name, path;
    bool operator==(const Sample&) const = default;
};

/** Part of a track's signal, taken behind its fader, that also goes to another track. */
struct Send {
    Id target = 0;
    float amount = 1.0f; // linear gain
    bool operator==(const Send&) const = default;
};

struct MixerTrack {
    Id id = 0;
    juce::String name;
    juce::uint32 colour = 0;
    float volume = 0.8f, pan = 0.0f;
    bool mute = false, solo = false;
    Id output = 0; // another mixer track; 0 for the master
    std::vector<Send> sends; // one per target
    std::vector<Device> effects;
    bool operator==(const MixerTrack&) const = default;
};
constexpr int maxEffects = 10;

struct PlaylistTrack {
    Id id = 0;
    juce::String name;
    juce::uint32 colour = 0;
    bool mute = false, solo = false;
    Id mixerTrack = 0; // where the audio clips of this track go
    bool operator==(const PlaylistTrack&) const = default;
};

enum class ClipKind { pattern, audio, automation };

constexpr double minClipSpeed = 0.25, maxClipSpeed = 4.0;

struct Clip {
    Id id = 0;
    ClipKind kind = ClipKind::pattern;
    Id track = 0;
    Id source = 0; // pattern, sample or automation
    int start = 0, length = ticksPerBeat * 4;
    int offset = 0;             // ticks skipped at the start of a pattern or automation
    double audioOffset = 0.0;   // seconds skipped at the start of an audio file
    float gain = 1.0f;          // this and the following: audio clips
    double speed = 1.0;         // how fast the file plays, unless it follows the tempo
    double tempo = 0.0;         // the file's own tempo in BPM, to follow the project's; 0 to ignore it
    float pitch = 0.0f;         // semitones
    bool keepPitch = true;      // false: the pitch follows the speed, as on tape
    bool reverse = false;
    int fadeIn = 0, fadeOut = 0; // ticks
    bool mute = false;
    int end() const { return start + length; }
    bool operator==(const Clip&) const = default;
};

/** A named place in the song. */
struct Marker {
    Id id = 0;
    int tick = 0;
    juce::String name;
    bool operator==(const Marker&) const = default;
};

struct AutomationPoint {
    int tick = 0;
    float value = 0.0f; // proportion of the parameter's range
    float curve = 0.0f; // bend towards the next point, -1..1
    bool operator==(const AutomationPoint&) const = default;
};

struct Automation {
    Id id = 0;
    juce::String name;
    juce::uint32 colour = 0;
    Id target = 0; // channel, mixer track or device; 0 for the project
    juce::String param;
    Cow<std::vector<AutomationPoint>> points; // sorted by tick
    float valueAt(double tick) const;
    bool operator==(const Automation&) const = default;
};

/** A knob or fader of a MIDI device that moves a control of the project. */
struct ControllerLink {
    int channel = 1, controller = 0; // MIDI channel 1 to 16, controller number 0 to 127
    Id target = 0;                   // as in automation
    juce::String param;
    bool operator==(const ControllerLink&) const = default;
};

/** One syllable of a line, with its note. */
struct Syllable {
    juce::String text;       // as written, with punctuation: "red,"
    bool joined = false;     // goes on with the word of the syllable before it
    int start = 0, length = ticksPerStep; // from the start of the phrase
    int key = 60;
    juce::String phonemes;   // on the first syllable of a word: its pronunciation in ARPAbet, if not that of the dictionary
    int end() const { return start + length; }
    bool operator==(const Syllable&) const = default;
};

/** One line of lyrics. The audio made from it is an ordinary clip. */
struct VocalPhrase {
    Id id = 0;
    int start = 0;
    std::vector<Syllable> syllables; // sorted by start, one at a time
    float expression = 0.5f;         // how far the voice moves away from an even tone
    int seed = 1;                    // another seed is another take
    Id clip = 0;                     // the current take on the playlist; 0 for none
    juce::String take;               // what that take was made from, see Vocals::fingerprint
    int takeStart = 0, takeLength = 0; // ticks: where the clip was put, to tell whether it was moved or cut since

    int length() const { return syllables.empty() ? 0 : syllables.back().end(); }
    int end() const { return start + length(); }
    juce::String text() const;
    bool operator==(const VocalPhrase&) const = default;
};

enum class VocalDelivery { rap, sung, spoken };

/** A voice and what it sings. How it is calculated is a setting of the computer and not of the project. */
struct VocalTrack {
    Id id = 0;
    juce::String name;
    juce::String engine, voice; // see vocals/VocalEngine.h; unknown ones are kept
    VocalDelivery delivery = VocalDelivery::rap;
    int transpose = 0;          // semitones
    Id track = 0;               // playlist track for the takes
    Cow<std::vector<VocalPhrase>> phrases; // sorted by start
    bool operator==(const VocalTrack&) const = default;
};
constexpr int maxSyllables = 200, maxPhraseStart = maxTick - maxPatternTicks; // a phrase is not longer than a pattern can be

struct Project {
    juce::String title, author;
    double bpm = 120.0;
    int beatsPerBar = 4;
    float swing = 0.0f;
    int key = 0;         // 0 is C, 11 is B
    juce::String scale;  // a name from scaleTypes(); empty when the song has none
    bool loopEnabled = false;
    int loopStart = 0, loopEnd = 0;

    std::vector<Sample> samples;
    std::vector<Channel> channels;
    std::vector<Pattern> patterns;
    std::vector<MixerTrack> mixer; // the first one is the master
    std::vector<PlaylistTrack> tracks;
    std::vector<Automation> automations;
    Cow<std::vector<Clip>> clips; // sorted by start
    std::vector<Marker> markers;  // sorted by tick
    std::vector<ControllerLink> controllers;
    std::vector<VocalTrack> vocals;

    Id nextId = 1;
    Id newId() { return nextId++; }

    int ticksPerBar() const { return beatsPerBar * ticksPerBeat; }
    int songLength() const; // end of the last clip, rounded up to a bar; 0 when empty
    const MixerTrack& master() const { return mixer.front(); }

    const Channel* findChannel(Id) const;
    const Pattern* findPattern(Id) const;
    const Sample* findSample(Id) const;
    const MixerTrack* findMixerTrack(Id) const;
    const PlaylistTrack* findTrack(Id) const;
    const Automation* findAutomation(Id) const;
    const Clip* findClip(Id) const;
    const VocalTrack* findVocal(Id) const;
    const VocalPhrase* findPhrase(Id) const;
    const Device* findDevice(Id) const; // instruments and effects
    /** The send of a mixer track that is automated as `param` (see sendParam), or nullptr. */
    const Send* findSend(Id track, const juce::String& param) const;

    /** How fast an audio clip plays its file; follows the project tempo, but not tempo automation. */
    double speedOf(const Clip&) const;

    /** The parameter that automation of `target` and `param` controls, or nullptr. */
    const ParamSpec* findParam(Id target, const juce::String& param) const;
    float paramValue(Id target, const juce::String& param) const;
    const ControllerLink* findController(Id target, const juce::String& param) const;
    juce::String describeTarget(Id target, const juce::String& param) const;

    bool operator==(const Project&) const = default;
};

/** A new project: a drum kit, a synth, one empty pattern, mixer and playlist tracks. */
Project createDefaultProject();
/** The smallest valid project: a master track, one pattern and a few playlist tracks. */
Project createEmptyProject();

/** Friendly colours assigned in turn to new items. */
juce::uint32 paletteColour(int index);

template <typename T>
T* findById(std::vector<T>& items, Id id) {
    for (auto& item : items)
        if (item.id == id)
            return &item;
    return nullptr;
}
template <typename T>
const T* findById(const std::vector<T>& items, Id id) {
    return findById(const_cast<std::vector<T>&>(items), id);
}

} // namespace sonarium
