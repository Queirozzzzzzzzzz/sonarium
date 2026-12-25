#pragma once

#include "core/Model.h"

namespace sonarium {

/** Reads and writes `.sonarium` files. */
namespace ProjectFile {

inline const juce::String extension = ".sonarium";

/** Atomic: a failed or interrupted save leaves the previous file intact. Samples in or below the
    project's folder are stored with a relative path, so the folder can be moved. */
juce::Result save(const Project&, const juce::File&);

/** Samples that cannot be found are searched for next to the project and in `searchFolders`;
    the ones still missing keep their old path and can be relinked. */
juce::Result load(const juce::File&, Project&, const juce::StringArray& searchFolders = {});

/** Copies every sample into "<project name> samples" beside the project and saves. */
juce::Result saveWithSamples(Project&, const juce::File&);

/** Samples whose file does not exist. */
std::vector<Id> missingSamples(const Project&);

} // namespace ProjectFile
} // namespace sonarium
