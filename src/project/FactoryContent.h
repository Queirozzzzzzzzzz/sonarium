#pragma once

#include <juce_core/juce_core.h>

namespace sonarium {

/** Sounds built into the executable. Projects refer to them as "factory:Drums/Kick Deep.wav", so
    the reference works on any computer. They are unpacked once into the application data folder. */
namespace FactoryContent {
inline const juce::String prefix = "factory:";

juce::File folder();
/** Unpacks whatever is missing or outdated. */
void unpack();
/** The file behind a sample path; also accepts ordinary absolute paths. */
juce::File resolve(const juce::String& path);
/** The path to store for a file: "factory:..." for factory sounds, otherwise absolute. */
juce::String pathFor(const juce::File& file);
/** A text asset compiled into the executable, or an empty string. */
juce::String textAsset(const juce::String& fileName);
/** Any asset compiled into the executable, or an empty block. */
juce::MemoryBlock asset(const juce::String& fileName);
}

/** %APPDATA%/Sonarium, or the folder given by the SONARIUM_DATA environment variable. */
juce::File appDataFolder();

} // namespace sonarium
