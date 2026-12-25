#pragma once

#include "audio/Engine.h"
#include "audio/Recorder.h"

#include <juce_audio_devices/juce_audio_devices.h>

namespace sonarium {

/** Connects the engine to audio and MIDI devices. */
class AudioHost : private juce::AudioIODeviceCallback, private juce::MidiInputCallback {
public:
    AudioHost(Engine&, Recorder&);
    ~AudioHost() override;

    /** Opens the saved device, or the default output. Returns an error to show, or an empty string. */
    juce::String open(const juce::XmlElement* savedState);
    void close();

    juce::AudioDeviceManager& devices() { return manager; }
    bool isRunning() const { return running; }
    /** Opens the default microphone if no input is active yet. */
    juce::String enableInput();
    int numInputs() const { return inputs; }
    /** Samples between playing a sound and recording it. */
    int roundTripLatency() const;
    /** Discards all output; used by automated tests. */
    void setSilent(bool shouldBeSilent) { silent = shouldBeSilent; }

    /** Any MIDI note arrived since the last call. */
    bool takeMidiActivity() { return midiActivity.exchange(false); }

private:
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage&) override;

    Engine& engine;
    Recorder& recorder;
    juce::AudioDeviceManager manager;
    juce::CriticalSection midiLock; // several MIDI devices may call at once; the engine queue takes one writer
    std::atomic<bool> ready { false }, running { false }, silent { false }, midiActivity { false };
    std::atomic<int> inputs { 0 };
    JUCE_DECLARE_WEAK_REFERENCEABLE(AudioHost)
};

} // namespace sonarium
