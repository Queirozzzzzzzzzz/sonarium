#pragma once

#include "ui/Shell.h"

namespace sonarium {

/** A menu with the parameters of a hosted plugin; choosing one creates an automation clip.
    The parameter that was moved last comes first. Empty when the plugin is not loaded. */
juce::PopupMenu pluginParameterMenu(Shell&, Id device);

} // namespace sonarium
