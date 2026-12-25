#pragma once

#include "core/Model.h"

namespace sonarium {

/** Named parameter sets for the built-in devices. Factory presets are compiled in; the user's are
    JSON files in %APPDATA%/Sonarium/Presets/<device type>. */
namespace Presets {

struct Preset {
    juce::String name;
    juce::var params;
    juce::File file; // the user's presets only
};

std::vector<Preset> list(const juce::String& deviceType);
/** Arguments for device.set that load a preset; parameters it does not mention get their defaults. */
juce::var argsFor(const Device&, const Preset&);
juce::Result save(const Device&, const juce::String& name);

} // namespace Presets
} // namespace sonarium
