#include <juce_audio_processors/juce_audio_processors.h>

/** A tiny VST3 for the hosting tests: a sine instrument, or a gain effect, with one parameter. */
class TestPlugin : public juce::AudioProcessor {
public:
    TestPlugin()
        : AudioProcessor(JucePlugin_IsSynth ? BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo())
                                            : BusesProperties().withInput("In", juce::AudioChannelSet::stereo()).withOutput("Out", juce::AudioChannelSet::stereo())) {
        addParameter(level = new juce::AudioParameterFloat(juce::ParameterID("level", 1), "Level", 0.0f, 1.0f, 0.5f));
    }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return JucePlugin_IsSynth != 0; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor(*this); }
    void prepareToPlay(double newRate, int) override { rate = newRate; key = -1; }
    void releaseResources() override {}

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override {
        if (! JucePlugin_IsSynth) {
            audio.applyGain(level->get());
            return;
        }
        audio.clear();
        auto next = midi.begin();
        for (int i = 0; i < audio.getNumSamples(); ++i) {
            for (; next != midi.end() && (*next).samplePosition <= i; ++next) {
                const auto m = (*next).getMessage();
                if (m.isNoteOn()) { key = m.getNoteNumber(); phase = 0.0; }
                else if (m.isNoteOff() && m.getNoteNumber() == key) key = -1;
                else if (m.isPitchWheel()) bend = std::pow(2.0, (m.getPitchWheelValue() - 8192) / 8192.0 * 2.0 / 12.0);
            }
            if (key < 0)
                continue;
            const float value = level->get() * (float) std::cos(phase);
            phase += juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz(key) * bend / rate;
            for (int c = 0; c < audio.getNumChannels(); ++c)
                audio.setSample(c, i, value);
        }
    }

    void getStateInformation(juce::MemoryBlock& data) override { juce::MemoryOutputStream(data, false).writeFloat(level->get()); }
    void setStateInformation(const void* data, int size) override { *level = juce::MemoryInputStream(data, (size_t) size, false).readFloat(); }

private:
    juce::AudioParameterFloat* level;
    double rate = 44100.0, phase = 0.0, bend = 1.0;
    int key = -1;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TestPlugin(); }
