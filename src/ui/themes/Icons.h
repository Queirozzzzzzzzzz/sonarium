#pragma once

#include "ui/themes/Theme.h"

namespace sonarium {

/** Original icons drawn as small SVGs. Aero mode shows them in glossy Windows 7 colours, the standard
    theme in one colour. */
enum class Icon {
    play, pause, stop, record, loop, metronome, pattern, song, playlist, pianoRoll, channelRack, mixer, browser,
    newFile, open, save, undo, redo, folder, audioFile, midiFile, projectFile, plus, minus, close, settings, pencil, select, slice,
    erase, mute, magnet, synth, drum, plugin, effect, search, refresh, note, sun, moon, keyboard, microphone, exportAudio, piano, chevronDown, up, down, power, bubble, count
};

namespace icons {
void draw(juce::Graphics&, Icon, juce::Rectangle<float>, const Theme&, float opacity = 1.0f);
/** Draws in one colour regardless of the theme. */
void draw(juce::Graphics&, Icon, juce::Rectangle<float>, juce::Colour);
std::unique_ptr<juce::Drawable> create(Icon, const Theme&);
/** The application icon, also exported to assets/icon.png. */
void drawLogo(juce::Graphics&, juce::Rectangle<float>);
}

} // namespace sonarium
