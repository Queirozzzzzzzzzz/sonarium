#pragma once

#include "ui/themes/Theme.h"

namespace sonarium {

/** The scenery behind the workspace, and a blurred copy of it that translucent frames show, so glass
    costs one image copy instead of a blur per frame. */
class Backdrop {
public:
    /** Says how it should look. It is rendered when it is painted next, so several changes cost one. */
    void update(juce::Rectangle<int> area, float scale, const Theme&);

    void paint(juce::Graphics&, juce::Rectangle<int> area) const;
    /** Fills `area` with frosted scenery. `origin` is the graphics context's position on the backdrop. */
    void paintGlass(juce::Graphics&, juce::Rectangle<int> area, juce::Point<int> origin) const;

private:
    void render() const;

    mutable juce::Image sharp, frosted;
    juce::Rectangle<int> bounds;
    float pixelScale = 0.0f;
    std::optional<Theme> theme;
    mutable bool stale = false;
};

} // namespace sonarium
