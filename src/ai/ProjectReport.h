#pragma once

#include "audio/OfflineRenderer.h"

namespace sonarium {

/** What an agent needs to know about a project that it can neither see nor hear. */
namespace ProjectReport {

/** Channels, patterns, mixer and arrangement by name, without the single notes. */
juce::var summary(const Project&);
/** The notes of a pattern as rows of [id, start, length, key, velocity]. */
juce::var notes(const Project&, const Pattern&);

/** Renders the song and looks for faults. "errors" are broken things, such as clipping or missing files;
    "warnings" may be intended. The rest are measurements of the mix, its sections and mixer tracks. */
juce::var check(const Project&, SampleLibrary&, PluginProvider* = nullptr, const juce::StringArray& missingPlugins = {});

/** JSON with one line for each entry of a list: short, and still readable. */
juce::String toText(const juce::var&);

} // namespace ProjectReport
} // namespace sonarium
