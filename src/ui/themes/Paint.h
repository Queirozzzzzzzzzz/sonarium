#pragma once

#include "ui/themes/Theme.h"

namespace sonarium {

/** Drawing shared by the LookAndFeel and custom components. */
namespace paint {

enum class ButtonState { normal, hover, down, on };

void button(juce::Graphics&, juce::Rectangle<float>, const Theme&, ButtonState, float radius = -1.0f,
            bool flatLeft = false, bool flatRight = false);
/** A sunken field for text and values. */
void field(juce::Graphics&, juce::Rectangle<float>, const Theme&, bool focused = false);
/** The dark glass read-out. */
void lcd(juce::Graphics&, juce::Rectangle<float>, const Theme&);
/** A strip that carries tools inside a panel. */
void toolbar(juce::Graphics&, juce::Rectangle<int>, const Theme&);
/** Row highlight as in the Windows 7 explorer. */
void selection(juce::Graphics&, juce::Rectangle<float>, const Theme&, bool hoverOnly);
/** The shine on the upper half of an area. */
void shine(juce::Graphics&, juce::Rectangle<float>, float radius, float strength);
/** A glossy round knob. `proportion` is the pointer position; `origin` is where the arc starts. */
void knob(juce::Graphics&, juce::Rectangle<float>, const Theme&, float proportion, float origin, juce::Colour, bool hovered, bool enabled);
/** The cap of a mixer fader. */
void faderCap(juce::Graphics&, juce::Rectangle<float>, const Theme&, bool hovered, bool vertical);
/** A coloured block for notes and clips. */
void block(juce::Graphics&, juce::Rectangle<float>, juce::Colour, const Theme&, bool selected, float radius = 2.0f);
/** A round or square light. */
void led(juce::Graphics&, juce::Rectangle<float>, juce::Colour, bool on, const Theme&);
/** Text with a soft glow behind it, for titles on glass. */
void glowingText(juce::Graphics&, const juce::String&, juce::Rectangle<int>, const Theme&, juce::Justification, bool bold = false);

juce::Colour textOn(juce::Colour background);

} // namespace paint
} // namespace sonarium
