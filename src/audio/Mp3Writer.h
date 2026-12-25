#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace sonarium {

/** Encodes MP3 with the encoder that ships with Windows (Media Foundation). */
namespace Mp3Writer {
bool isAvailable();
/** Stereo, 320 kbit/s; 44.1 or 48 kHz only. Returns nullptr on failure. */
std::unique_ptr<juce::AudioFormatWriter> create(const juce::File&, double sampleRate);
}

} // namespace sonarium
