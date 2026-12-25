#pragma once

#include "audio/OfflineRenderer.h"

namespace sonarium {

struct ExportOptions {
    enum class Format { wav16, wav24, wav32, flac24, mp3 };

    RenderOptions render;
    Format format = Format::wav24;
    bool stems = false; // one file per mixer track instead of the mix
};

/** Writes rendered audio to files. */
class AudioExport {
public:
    static juce::String extensionFor(ExportOptions::Format);
    static juce::String nameFor(ExportOptions::Format);
    static std::vector<ExportOptions::Format> availableFormats();

    /** Message thread; loads samples and creates plugins. With stems, `target`'s name becomes the prefix. */
    AudioExport(const Project&, const ExportOptions&, const juce::File& target, SampleLibrary&, PluginProvider* = nullptr);

    /** Any thread. Files appear only when everything succeeded. */
    juce::Result run(const std::function<bool(float)>& progress);

    const std::vector<juce::File>& files() const { return outputFiles; }

private:
    ExportOptions options;
    std::vector<Id> stemTracks;
    std::vector<juce::File> outputFiles;
    OfflineRenderer renderer;
};

} // namespace sonarium
