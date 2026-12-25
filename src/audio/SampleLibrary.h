#pragma once

#include "audio/TimeStretch.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <map>
#include <set>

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

    /** The same for a stretched, transposed or reversed version of a file. */
    using VariantKey = std::pair<juce::String, SampleVariant>;
    SamplePtr get(const juce::String& path, const SampleVariant&);
    SamplePtr getNow(const juce::String& path, const SampleVariant&);
    /** Forgets all other variants and cancels those still being made. */
    void keepVariants(const std::set<VariantKey>&);
    bool preparing() const;

    /** Forgets failures and unused samples, so that they are looked up again. */
    void refresh();
    /** Forgets sounds that nothing plays, such as those only heard in the browser, once they take more than this. */
    void releaseUnused(juce::int64 maxBytes);

    /** Files this app can read, as a wildcard such as "*.wav;*.mp3". */
    juce::String supportedWildcard() const { return formats.getWildcardForAllFormats(); }
    bool canRead(const juce::File&) const;

    juce::AudioFormatManager& formatManager() { return formats; }

private:
    struct Entry { State state = State::loading; SamplePtr data; };
    struct Variant { SamplePtr data; std::shared_ptr<std::atomic<bool>> cancelled; };
    SamplePtr decode(const juce::String& path);

    juce::AudioFormatManager formats;
    std::map<juce::String, Entry> entries;
    std::map<VariantKey, Variant> variants;
    juce::ThreadPool pool { juce::ThreadPoolOptions {}.withThreadName("Samples").withNumberOfThreads(2) };
    JUCE_DECLARE_WEAK_REFERENCEABLE(SampleLibrary)
};

} // namespace sonarium
