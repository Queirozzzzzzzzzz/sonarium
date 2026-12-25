#pragma once

#include "ui/Shell.h"

namespace sonarium {

/** Adds submenus to automate the parameters of a hosted plugin and to link them to a MIDI device. The
    parameter that was moved last comes first. Adds nothing when the plugin is not loaded. */
void addPluginParameterItems(juce::PopupMenu&, Shell&, const Device&);

} // namespace sonarium
