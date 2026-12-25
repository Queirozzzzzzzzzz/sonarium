#pragma once

#include "ui/themes/Theme.h"

namespace sonarium {

/** The scenery behind the workspace, and a blurred copy of it that translucent frames show, so glass
    costs one image copy instead of a blur per frame. */
class Backdrop {
public:
    /** Renders again only if something changed. */
    void update(juce::Rectangle<int> area, float scale, const Theme&);

    void paint(juce::Graphics&, juce::Rectangle<int> area) const;
    /** Fills `area` with frosted scenery. `origin` is the graphics context's position on the backdrop. */
    void paintGlass(juce::Graphics&, juce::Rectangle<int> area, juce::Point<int> origin) const;

private:
    juce::Image sharp, frosted;
    juce::Rectangle<int> bounds;
    float pixelScale = 0.0f;
    std::tuple<bool, bool, int> key;
};

} // namespace sonarium
