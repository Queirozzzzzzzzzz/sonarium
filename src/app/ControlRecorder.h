#pragma once

#include "core/Model.h"

namespace sonarium {

/** Turns knob and fader movements during playback into automation curves.

    It compares versions of the project, so it hears every control, whoever moved it. When the song
    loops, a later pass replaces the parts of an earlier one in which the control was moved again. */
class ControlRecorder {
public:
    struct Take {
        Id target = 0;
        juce::String param;
        float original = 0.0f; // the value before the take
        int start = 0;         // of the clip, in song ticks
        std::vector<AutomationPoint> points; // from the start of the clip
    };

    /** Takes note of what changed. Returns the controls that moved for the first time. */
    std::vector<std::pair<Id, juce::String>> follow(const Project& before, const Project& now, int tick);
    /** Takes note of one movement, for controls that do not change the project. True if it is the first of this one. */
    bool move(Id target, const ParamSpec&, const juce::String& param, float from, float to, int tick);
    /** Returns the curves, with only the points they need, and forgets everything. */
    std::vector<Take> finish();

private:
    struct Control {
        float original = 0.0f, lastValue = 0.0f;
        int start = 0, last = 0;
        std::map<int, float> points; // proportions by song tick
    };
    std::map<std::pair<Id, juce::String>, Control> controls;
};

} // namespace sonarium
