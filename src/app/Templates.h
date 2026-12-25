#pragma once

#include "core/Model.h"

namespace sonarium {

/** Projects to start from. The factory ones are command scripts compiled into the program; the user's
    are project files in %APPDATA%/Sonarium/Templates. */
namespace Templates {

struct Template {
    juce::String name, asset; // the script, for factory templates
    juce::File file;          // for the user's
};

std::vector<Template> list();
juce::Result load(const Template&, Project&, const juce::StringArray& sampleFolders = {});
/** Replaces the user's template of the same name. */
juce::Result save(const Project&, const juce::String& name);

/** Runs a script from the program's assets on an empty project. */
juce::Result runScript(const juce::String& asset, Project&);

} // namespace Templates
} // namespace sonarium
