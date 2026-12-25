#pragma once

#include "ui/Shell.h"

namespace sonarium {

/** The small window with the sound of one audio clip: level, pitch, speed, direction and fades. */
void showClipSettings(Session&, Id clip, juce::Rectangle<int> screenArea);
/** For screenshots and tests. */
std::unique_ptr<juce::Component> createClipSettings(Session&, Id clip);

} // namespace sonarium
