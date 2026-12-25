#include "app/AudioHost.h"

namespace sonarium {

AudioHost::AudioHost(Engine& e, Recorder& r) : engine(e), recorder(r) {}
AudioHost::~AudioHost() { close(); }

juce::String AudioHost::open(const juce::XmlElement* savedState) {
    // Outputs only, unless the user chose an input: the microphone is not touched until they record.
    const bool wantsInput = savedState != nullptr && savedState->getStringAttribute("audioInputDeviceName").isNotEmpty();
    const auto error = manager.initialise(wantsInput ? 2 : 0, 2, savedState, true);
    manager.addMidiInputDeviceCallback({}, this);
    for (const auto& device : juce::MidiInput::getAvailableDevices())
        if (savedState == nullptr)
            manager.setMidiInputDeviceEnabled(device.identifier, true);
    manager.addAudioCallback(this);
    return error;
}

void AudioHost::close() {
    manager.removeAudioCallback(this);
    manager.removeMidiInputDeviceCallback({}, this);
    manager.closeAudioDevice();
}

juce::String AudioHost::enableInput() {
    if (inputs > 0)
        return {};
    auto setup = manager.getAudioDeviceSetup();
    if (setup.inputDeviceName.isEmpty())
        if (auto* type = manager.getCurrentDeviceTypeObject()) {
            const auto names = type->getDeviceNames(true);
            setup.inputDeviceName = names[std::max(0, type->getDefaultDeviceIndex(true))];
        }
    if (setup.inputDeviceName.isEmpty())
        return "No recording device was found";
    setup.useDefaultInputChannels = false;
    setup.inputChannels.setRange(0, 2, true);
    const auto error = manager.setAudioDeviceSetup(setup, true);
    return error.isNotEmpty() ? error : inputs == 0 ? juce::String("The recording device has no usable input") : juce::String();
}

int AudioHost::roundTripLatency() const {
    auto* device = manager.getCurrentAudioDevice();
    return device == nullptr ? 0 : device->getInputLatencyInSamples() + device->getOutputLatencyInSamples();
}

void AudioHost::audioDeviceAboutToStart(juce::AudioIODevice* device) {
    ready = false;
    inputs = device->getActiveInputChannels().countNumberOfSetBits();
    const auto start = [this, rate = device->getCurrentSampleRate()] {
        engine.prepare(rate);
        ready = true;
    };
    // The engine rebuilds its processors on the message thread; until then the callback is silent.
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        start();
    else
        juce::MessageManager::callAsync([start, weak = juce::WeakReference<AudioHost>(this)] { if (weak != nullptr) start(); });
    running = true;
}

void AudioHost::audioDeviceStopped() {
    ready = false;
    running = false;
}

void AudioHost::audioDeviceIOCallbackWithContext(const float* const* input, int numInputs, float* const* output, int numOutputs,
                                                 int numSamples, const juce::AudioIODeviceCallbackContext&) {
    if (ready) {
        // A take begins exactly with the song, also after a count-in
        if (const int from = engine.rollingFrom(numSamples); from < numSamples && numInputs > 0) {
            const float* rest[2] = { input[0] + from, input[numInputs > 1 ? 1 : 0] + from };
            recorder.write(rest, std::min(2, numInputs), numSamples - from);
        }
        engine.process(output, numOutputs, numSamples);
    }
    if (! ready || silent)
        for (int c = 0; c < numOutputs; ++c)
            juce::FloatVectorOperations::clear(output[c], numSamples);
}

void AudioHost::handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) {
    if (! message.isNoteOnOrOff())
        return;
    const juce::ScopedLock lock(midiLock);
    engine.playMidiNote({ 0, message.getNoteNumber(), message.getFloatVelocity(), message.isNoteOn() });
    midiActivity = true;
}

} // namespace sonarium
