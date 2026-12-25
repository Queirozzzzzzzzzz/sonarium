#pragma once

#include "app/MidiInputs.h"
#include "app/Preferences.h"
#include "audio/Engine.h"
#include "audio/Recorder.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <bitset>

namespace sonarium {

/** Connects the engine to audio and MIDI devices. */
class AudioHost : private juce::AudioIODeviceCallback, private juce::MidiInputCallback, private juce::ChangeListener {
public:
    AudioHost(Engine&, Recorder&, Preferences&);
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
    /** Something the user should know about the devices, and whether it is a problem. */
    std::function<void(const juce::String&, bool)> onNotice;
    /** On the message thread, before the engine changes to the rate of a device that starts. */
    std::function<void()> beforeRestart;
    /** Discards all output; used by automated tests. */
    void setSilent(bool shouldBeSilent) { silent = shouldBeSilent; }

    /** Any MIDI note arrived since the last call. */
    bool takeMidiActivity() { return midiActivity.exchange(false); }
    /** A knob, fader or pedal that moved. The sustain pedal is not among them: it holds the notes. */
    struct Controller { int channel = 1, number = 0, value = 0; };
    bool nextController(Controller& c) { return controllers.pop(c); }
    /** Forgets held keys and the pedal, for example when a device was unplugged with the pedal down. */
    void releaseKeys();
    /** As if a MIDI device had sent it. */
    void receiveMidi(const juce::MidiMessage&);

private:
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    /** Remembers what outputs there are. True if one was added since the last look. */
    bool lookAtOutputs();
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) override { receiveMidi(m); }

    Engine& engine;
    Recorder& recorder;
    Preferences& prefs;
    juce::AudioDeviceManager manager;
    MidiInputs midiInputs;
    juce::StringArray outputs; // that were there at the last look
    juce::String outputType, lastOutput;
    juce::CriticalSection midiLock; // several MIDI devices may call at once; the engine queue takes one writer
    RealtimeQueue<Controller, 1024> controllers;
    std::bitset<128> pressed, sustained; // keys; sustained ones were released while the pedal was down
    bool pedal = false;
    std::atomic<bool> ready { false }, running { false }, silent { false }, midiActivity { false };
    std::atomic<int> inputs { 0 };
    JUCE_DECLARE_WEAK_REFERENCEABLE(AudioHost)
};

} // namespace sonarium
