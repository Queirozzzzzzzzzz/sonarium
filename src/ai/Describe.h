#pragma once

#include <juce_core/juce_core.h>

namespace sonarium {

/** What can be used in a script, as short text: a tenth of the size of CommandRegistry::describe(). */
namespace Describe {

/** One line for every command, device, factory sound folder, preset list and the scales. */
juce::String brief();

/** Everything about some of them: commands or groups of commands ("notes"), devices, "commands", "devices",
    "sounds", "presets", "scales" or the name of a preset. */
juce::Result details(const juce::StringArray& names, juce::String& text);

} // namespace Describe
} // namespace sonarium
