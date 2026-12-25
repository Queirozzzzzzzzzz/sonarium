#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>
#include <vector>

namespace sonarium {

/** Works out a tempo from taps. A pause of two seconds starts again. */
class TapCounter {
public:
    /** Returns the tempo once there are enough taps. */
    std::optional<double> tap(double seconds) {
        if (! times.empty() && seconds - times.back() > 2.0)
            times.clear();
        times.push_back(seconds);
        if (times.size() > 9)
            times.erase(times.begin());
        if (times.size() < 3)
            return {};
        return juce::jlimit(20.0, 400.0, 60.0 * (double) (times.size() - 1) / (times.back() - times.front()));
    }

private:
    std::vector<double> times;
};

/** Shows a button to tap next to a component. Any key works as well. */
void showTapTempo(juce::Component& at, std::function<void(double bpm)>);

} // namespace sonarium
