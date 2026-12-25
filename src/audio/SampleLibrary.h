#pragma once

#include "audio/SampleData.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <map>

namespace sonarium {

/** Loads audio files in the background and keeps those in use in memory.

    Message thread only, except that SampleData may be read anywhere. Sends a change message
    whenever a load finishes. */
class SampleLibrary : public juce::ChangeBroadcaster {
public:
    enum class State { loading, ready, missing };

    SampleLibrary();
    ~SampleLibrary() override;

    /** Returns the sample if it is loaded; otherwise starts loading it and returns nullptr. */
    SamplePtr get(const juce::String& path);
    /** Loads immediately if necessary. For offline rendering and the CLI. */
    SamplePtr getNow(const juce::String& path);
    State state(const juce::String& path) const;

    /** Forgets failures and unused samples, so that they are looked up again. */
    void refresh();

    /** Files this app can read, as a wildcard such as "*.wav;*.mp3". */
    juce::String supportedWildcard() const { return formats.getWildcardForAllFormats(); }
    bool canRead(const juce::File&) const;

    juce::AudioFormatManager& formatManager() { return formats; }

private:
    struct Entry { State state = State::loading; SamplePtr data; };
    SamplePtr decode(const juce::String& path);

    juce::AudioFormatManager formats;
    std::map<juce::String, Entry> entries;
    juce::ThreadPool pool { juce::ThreadPoolOptions {}.withThreadName("Samples").withNumberOfThreads(2) };
    JUCE_DECLARE_WEAK_REFERENCEABLE(SampleLibrary)
};

} // namespace sonarium
