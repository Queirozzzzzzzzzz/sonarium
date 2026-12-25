#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace sonarium {

/** A vertical gradient whose halves meet in a hard edge: the classic glossy button. */
struct Gloss {
    juce::Colour top, upperMiddle, lowerMiddle, bottom;
    juce::ColourGradient gradient(juce::Rectangle<float> area, bool horizontal = false) const;
};

/** All design tokens. There is one set for each of light/dark and Windows 7 Aero/standard; components
    use these values and never invent colours of their own. */
struct Theme {
    bool dark = false, aero = true;
    int hue = 200;

    juce::Colour accent, accentBright, accentSoft, onAccent, leaf, danger, warning;
    juce::Colour text, textMuted, textFaint;
    juce::Colour surface, surfaceSunken; // editors and lists
    juce::Colour line;                   // hairlines on surfaces
    juce::Colour glass, glassStrong, glassEdge, frameLine;
    juce::Colour titleGlow, shadow;

    Gloss button, buttonHover, buttonDown, toolbar, select, hover, scrollThumb, scrollThumbHover, closeButton, closeButtonHover;
    juce::Colour buttonLine, selectLine, hoverLine, scrollTrack;

    juce::Colour skyTop, skyUpper, skyMiddle, skyLower, skyBottom, caustic;
    float sceneOpacity = 1.0f;

    // Editing grids
    juce::Colour gridBack, gridShade, gridStep, gridBeat, gridBar, keyWhite, keyBlack, playhead;
    // Read-outs such as the position display
    juce::Colour lcdTop, lcdBottom, lcdText, lcdDim;
    // Level meters
    juce::Colour meterLow, meterMid, meterHigh, meterBack;

    float radiusSmall = 3.0f, radius = 4.0f, radiusLarge = 7.0f;

    static Theme create(bool dark, bool aero, int hue);

    /** The theme of the LookAndFeel that a component uses. */
    static const Theme& of(const juce::Component&);

    static juce::Font font(float pixelSize, bool bold = false);
};

} // namespace sonarium
