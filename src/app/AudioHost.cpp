#include "app/AudioHost.h"

namespace sonarium {

AudioHost::AudioHost(Engine& e, Recorder& r, Preferences& p) : engine(e), recorder(r), prefs(p) {
    midiInputs.isOpen = [this](const juce::String& id) { return manager.isMidiInputDeviceEnabled(id); };
    midiInputs.setOpen = [this](const juce::String& id, bool on) { manager.setMidiInputDeviceEnabled(id, on); };
    midiInputs.switchedOff = juce::StringArray::fromLines(prefs.values().getValue("midiInputsOff"));
}
AudioHost::~AudioHost() { close(); }

juce::String AudioHost::open(const juce::XmlElement* savedState) {
    // Outputs only, unless the user chose an input: the microphone is not touched until they record.
    const bool wantsInput = savedState != nullptr && savedState->getStringAttribute("audioInputDeviceName").isNotEmpty();
    const auto error = manager.initialise(wantsInput ? 2 : 0, 2, savedState, true);
    manager.addMidiInputDeviceCallback({}, this);
    manager.addAudioCallback(this);
    lookAtOutputs();
    lastOutput = manager.getCurrentAudioDevice() != nullptr ? manager.getAudioDeviceSetup().outputDeviceName : juce::String();
    if (const auto wanted = savedState != nullptr ? savedState->getStringAttribute("audioOutputDeviceName") : juce::String();
        onNotice && wanted.isNotEmpty() && lastOutput.isNotEmpty() && wanted != lastOutput)
        onNotice(wanted + " is not connected. The sound goes to " + lastOutput, true);
    changeListenerCallback(nullptr);
    manager.addChangeListener(this);
    return error;
}

bool AudioHost::lookAtOutputs() {
    auto* type = manager.getCurrentDeviceTypeObject();
    const auto name = type != nullptr ? type->getTypeName() : juce::String();
    const auto now = type != nullptr ? type->getDeviceNames(false) : juce::StringArray();
    // Another kind of driver lists other devices, but none of them was plugged in
    const bool added = name == outputType && std::any_of(now.begin(), now.end(), [this](const auto& n) { return ! outputs.contains(n); });
    outputType = name;
    outputs = now;
    return added;
}

/** Devices came, went or were chosen. JUCE itself changes to another output when the one in use disappears. */
void AudioHost::changeListenerCallback(juce::ChangeBroadcaster*) {
    juce::StringArray plugged;
    for (const auto& device : juce::MidiInput::getAvailableDevices())
        plugged.add(device.identifier);
    midiInputs.update(plugged);
    if (const auto off = midiInputs.switchedOff.joinIntoString("\n"); off != prefs.values().getValue("midiInputsOff"))
        prefs.values().setValue("midiInputsOff", off);

    const auto current = [this] { return manager.getCurrentAudioDevice() != nullptr ? manager.getAudioDeviceSetup().outputDeviceName : juce::String(); };
    const bool appeared = lookAtOutputs();
    if (const auto wanted = manager.createStateXml(); appeared) {
        const auto name = wanted != nullptr ? wanted->getStringAttribute("audioOutputDeviceName") : juce::String();
        if (manager.getCurrentAudioDevice() == nullptr || (name != current() && outputs.contains(name)))
            manager.initialise(wanted != nullptr && wanted->getStringAttribute("audioInputDeviceName").isNotEmpty() ? 2 : 0, 2, wanted.get(), true);
    }
    const auto previous = std::exchange(lastOutput, current());
    if (onNotice && previous.isNotEmpty() && previous != lastOutput && ! outputs.contains(previous))
        onNotice(lastOutput.isEmpty() ? previous + " was disconnected. There is no sound until an output is connected"
                                      : previous + " was disconnected. The sound now goes to " + lastOutput, true);
    else if (onNotice && previous != lastOutput && appeared && lastOutput.isNotEmpty())
        onNotice("The sound goes to " + lastOutput, false);
}

void AudioHost::close() {
    manager.removeChangeListener(this);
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
        if (beforeRestart)
            beforeRestart();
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

void AudioHost::releaseKeys() {
    const juce::ScopedLock lock(midiLock);
    pedal = false;
    pressed.reset();
    sustained.reset();
    engine.midiBend = 0.0f;
}

void AudioHost::receiveMidi(const juce::MidiMessage& message) {
    const juce::ScopedLock lock(midiLock);
    const auto play = [this](int key, float velocity, bool on) { engine.playMidiNote({ 0, key, velocity, on }); };
    if (message.isNoteOnOrOff()) {
        const int key = message.getNoteNumber();
        const auto index = (size_t) key;
        pressed[index] = message.isNoteOn();
        midiActivity = true;
        if (message.isNoteOff() && pedal) {
            sustained[index] = true;
            return;
        }
        if (sustained[index]) { // played again under the pedal
            sustained[index] = false;
            play(key, 0.0f, false);
        }
        play(key, message.getFloatVelocity(), message.isNoteOn());
    } else if (message.isSustainPedalOn() || message.isSustainPedalOff()) {
        pedal = message.isSustainPedalOn();
        for (int key = 0; key < 128 && ! pedal; ++key)
            if (sustained[(size_t) key] && ! pressed[(size_t) key])
                play(key, 0.0f, false);
        if (! pedal)
            sustained.reset();
    } else if (message.isPitchWheel()) {
        engine.midiBend = (float) (message.getPitchWheelValue() - 8192) / 4096.0f; // two semitones each way
    } else if (message.isController() && message.getControllerNumber() < 120) { // the rest are commands, not knobs
        controllers.push({ message.getChannel(), message.getControllerNumber(), message.getControllerValue() });
    }
}

} // namespace sonarium
