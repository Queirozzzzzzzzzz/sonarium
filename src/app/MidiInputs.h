#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <map>

namespace sonarium {

/** Decides which MIDI inputs are open: every one that is plugged in, except those the user switched off. */
class MidiInputs {
public:
    std::function<bool(const juce::String&)> isOpen;
    std::function<void(const juce::String&, bool)> setOpen;
    juce::StringArray switchedOff;

    /** Call when devices came, went, or were switched. */
    void update(const juce::StringArray& plugged) {
        std::erase_if(present, [&](const auto& p) { return ! plugged.contains(p.first); });
        for (const auto& id : plugged) {
            const auto [found, isNew] = present.try_emplace(id, false);
            const bool wasOpen = found->second;
            if (isNew) {
                if (isOpen(id))
                    setOpen(id, false); // a connection from before it was unplugged is dead
                if (! switchedOff.contains(id))
                    setOpen(id, true);
            } else if (wasOpen && ! isOpen(id)) {
                switchedOff.addIfNotAlreadyThere(id);
            } else if (! wasOpen && isOpen(id)) {
                switchedOff.removeString(id);
            }
            found->second = isOpen(id);
        }
    }

private:
    std::map<juce::String, bool> present; // and whether it was open
};

} // namespace sonarium
