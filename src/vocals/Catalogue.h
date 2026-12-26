#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace sonarium {

/** The optional files of the vocal engines, in %APPDATA%/Sonarium/vocals or the folder in SONARIUM_VOCALS. Sonarium only looks at what is there;
    scripts/install_vocals.ps1 reads the same list and downloads them. */
class Catalogue {
public:
    struct File { juce::String name, sha256, url; juce::int64 bytes = 0; };
    struct Pack {
        juce::String id, name, licence;
        juce::String backend, folder;           // runtimes only
        juce::String engine, precision;         // models only
        juce::int64 memory = 0, videoMemory = 0; // bytes that a job needs free
        std::vector<File> files;

        bool isRuntime() const { return backend.isNotEmpty(); }
        juce::int64 bytes() const;
    };

    static const std::vector<Pack>& packs();
    static const Pack* find(const juce::String& id);
    /** The version of the runtime and models, part of what a result depends on. */
    static juce::String version();

    static juce::File folder();
    static bool isInstalled(const Pack&);
    /** The folder with audiocpp.dll for a backend, or a file that does not exist. */
    static juce::File runtime(const juce::String& backend);
    static juce::File model(const Pack&);

    /** Takes over a file that was downloaded elsewhere, if its checksum is that of a known one. Slow; not for the message thread. */
    static juce::Result import(const juce::File&, juce::String& message);
};

} // namespace sonarium
