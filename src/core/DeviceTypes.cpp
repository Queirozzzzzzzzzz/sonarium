#include "core/DeviceTypes.h"

#include "shared/Units.h"

namespace sonarium {

using Scale = ParamSpec::Scale;
using Kind = DeviceType::Kind;

float ParamSpec::constrain(float value) const {
    if (! std::isfinite(value))
        return defaultValue;
    value = juce::jlimit(min, max, value);
    return scale == Scale::integer || scale == Scale::choice ? std::round(value) : value;
}

float ParamSpec::normalise(float value) const {
    value = constrain(value);
    if (scale == Scale::logarithmic)
        return std::log(value / min) / std::log(max / min);
    return (value - min) / (max - min);
}

float ParamSpec::denormalise(float proportion) const {
    proportion = juce::jlimit(0.0f, 1.0f, proportion);
    if (scale == Scale::logarithmic)
        return constrain(min * std::pow(max / min, proportion));
    return constrain(min + proportion * (max - min));
}

juce::String ParamSpec::format(float value) const {
    if (scale == Scale::choice)
        return choices[juce::roundToInt(value)];
    if (id == "root")
        return keyName(juce::roundToInt(value));
    if (unit == "Hz")
        return value >= 1000.0f ? juce::String(value / 1000.0f, 2) + " kHz" : juce::String(value, value < 10.0f ? 2 : 0) + " Hz";
    if (unit == "ms")
        return value >= 1000.0f ? juce::String(value / 1000.0f, 2) + " s" : juce::String(value, value < 10.0f ? 1 : 0) + " ms";
    if (unit == "%")
        return juce::String(juce::roundToInt(value * 100.0f)) + "%";
    if (scale == Scale::integer)
        return juce::String(juce::roundToInt(value)) + (unit.isEmpty() ? "" : " " + unit);
    return juce::String(value, 1) + (unit.isEmpty() ? "" : " " + unit);
}

int DeviceType::indexOf(const juce::String& paramId) const {
    for (size_t i = 0; i < params.size(); ++i)
        if (params[i].id == paramId)
            return (int) i;
    return -1;
}

std::vector<float> DeviceType::defaults() const {
    std::vector<float> values;
    for (const auto& p : params)
        values.push_back(p.defaultValue);
    return values;
}

namespace {

ParamSpec linear(const char* id, const char* name, float min, float max, float def, const char* unit = "") {
    return { id, name, min, max, def, unit, Scale::linear, {} };
}
ParamSpec logarithmic(const char* id, const char* name, float min, float max, float def, const char* unit) {
    return { id, name, min, max, def, unit, Scale::logarithmic, {} };
}
ParamSpec integer(const char* id, const char* name, int min, int max, int def, const char* unit = "") {
    return { id, name, (float) min, (float) max, (float) def, unit, Scale::integer, {} };
}
ParamSpec choice(const char* id, const char* name, juce::StringArray choices, int def) {
    return { id, name, 0.0f, (float) (choices.size() - 1), (float) def, "", Scale::choice, choices };
}
ParamSpec percent(const char* id, const char* name, float def, float min = 0.0f) {
    return linear(id, name, min, 1.0f, def, "%");
}

const juce::StringArray waves { "Sine", "Triangle", "Saw", "Square", "Pulse 25%" };
const juce::StringArray offOn { "Off", "On" };

ParamSpec glideTime() { return linear("glide", "Glide", 0, 1000, 0, "ms"); }

std::vector<DeviceType> createTypes() {
    std::vector<DeviceType> types {
        { "sampler", "Sampler", "Plays one audio file across the keyboard.", Kind::instrument, {
            linear("gain", "Gain", -24, 24, 0, "dB"),
            integer("root", "Root key", 0, 127, 60),
            linear("tune", "Fine tune", -100, 100, 0, "ct"),
            percent("start", "Start", 0),
            logarithmic("attack", "Attack", 0.1f, 5000, 0.1f, "ms"),
            logarithmic("decay", "Decay", 1, 10000, 300, "ms"),
            percent("sustain", "Sustain", 1),
            logarithmic("release", "Release", 1, 10000, 20, "ms"),
            choice("oneShot", "One-shot", offOn, 1),
            choice("reverse", "Reverse", offOn, 0),
            logarithmic("cutoff", "Low-pass", 20, 20000, 20000, "Hz"),
            percent("end", "End", 1),
            choice("loop", "Loop", { "Off", "Forward", "Ping-pong" }, 0),
            percent("loopStart", "Loop start", 0.5f),
            percent("loopFade", "Loop fade", 0.3f),
            choice("mono", "Mono", offOn, 0),
            glideTime() } },
        { "synth", "Aqua Synth", "Two-oscillator subtractive synthesizer.", Kind::instrument, {
            choice("osc1Wave", "Osc 1", waves, 2),
            integer("osc1Octave", "Octave 1", -3, 3, 0),
            choice("osc2Wave", "Osc 2", waves, 2),
            integer("osc2Octave", "Octave 2", -3, 3, 0),
            linear("osc2Detune", "Detune 2", -100, 100, 7, "ct"),
            percent("oscMix", "Osc mix", 0.5f),
            percent("noise", "Noise", 0),
            integer("unison", "Unison", 1, 7, 1),
            linear("spread", "Spread", 0, 60, 15, "ct"),
            logarithmic("cutoff", "Cutoff", 20, 20000, 6000, "Hz"),
            percent("resonance", "Resonance", 0.15f),
            linear("envAmount", "Env amount", -8, 8, 0, "oct"),
            logarithmic("filterAttack", "F attack", 0.5f, 10000, 1, "ms"),
            logarithmic("filterDecay", "F decay", 1, 10000, 300, "ms"),
            percent("filterSustain", "F sustain", 0.3f),
            logarithmic("filterRelease", "F release", 1, 10000, 200, "ms"),
            logarithmic("attack", "Attack", 0.5f, 10000, 2, "ms"),
            logarithmic("decay", "Decay", 1, 10000, 400, "ms"),
            percent("sustain", "Sustain", 0.7f),
            logarithmic("release", "Release", 1, 10000, 150, "ms"),
            logarithmic("lfoRate", "LFO rate", 0.05f, 20, 5, "Hz"),
            linear("lfoPitch", "LFO pitch", 0, 100, 0, "ct"),
            linear("lfoCutoff", "LFO cutoff", 0, 4, 0, "oct"),
            percent("drive", "Drive", 0),
            linear("gain", "Gain", -24, 12, 0, "dB"),
            choice("mono", "Mono", offOn, 0),
            glideTime() } },
        { "eq", "Equalizer", "Four bands plus low and high cut.", Kind::effect, {
            logarithmic("lowCut", "Low cut", 10, 2000, 10, "Hz"),
            logarithmic("lowFreq", "Low freq", 20, 1000, 100, "Hz"),
            linear("lowGain", "Low gain", -18, 18, 0, "dB"),
            logarithmic("midFreq", "Mid freq", 50, 5000, 500, "Hz"),
            linear("midGain", "Mid gain", -18, 18, 0, "dB"),
            logarithmic("midQ", "Mid Q", 0.2f, 10, 0.8f, ""),
            logarithmic("highMidFreq", "Hi-mid freq", 200, 15000, 2500, "Hz"),
            linear("highMidGain", "Hi-mid gain", -18, 18, 0, "dB"),
            logarithmic("highMidQ", "Hi-mid Q", 0.2f, 10, 0.8f, ""),
            logarithmic("highFreq", "High freq", 1000, 20000, 8000, "Hz"),
            linear("highGain", "High gain", -18, 18, 0, "dB"),
            logarithmic("highCut", "High cut", 500, 20000, 20000, "Hz") } },
        { "compressor", "Compressor", "Evens out loud and quiet passages.", Kind::effect, {
            linear("threshold", "Threshold", -60, 0, -18, "dB"),
            logarithmic("ratio", "Ratio", 1, 20, 4, ": 1"),
            logarithmic("attack", "Attack", 0.1f, 200, 10, "ms"),
            logarithmic("release", "Release", 5, 2000, 120, "ms"),
            linear("makeup", "Make-up", 0, 24, 0, "dB"),
            percent("mix", "Mix", 1) } },
        { "limiter", "Limiter", "Keeps peaks below a ceiling.", Kind::effect, {
            linear("gain", "Gain", 0, 24, 0, "dB"),
            linear("ceiling", "Ceiling", -24, 0, -0.3f, "dB"),
            logarithmic("release", "Release", 5, 1000, 100, "ms") } },
        { "reverb", "Reverb", "Room to hall ambience.", Kind::effect, {
            percent("size", "Size", 0.6f),
            percent("damping", "Damping", 0.4f),
            percent("width", "Width", 1),
            linear("preDelay", "Pre-delay", 0, 200, 10, "ms"),
            logarithmic("lowCut", "Low cut", 20, 1000, 120, "Hz"),
            percent("mix", "Mix", 0.25f) } },
        { "delay", "Delay", "Tempo-synced or free echo.", Kind::effect, {
            choice("sync", "Sync", offOn, 1),
            choice("division", "Division", { "1/32", "1/16", "1/8 T", "1/8", "1/8 D", "1/4", "1/4 D", "1/2" }, 4),
            logarithmic("time", "Time", 1, 2000, 350, "ms"),
            linear("feedback", "Feedback", 0, 0.95f, 0.4f, "%"),
            choice("pingPong", "Ping-pong", offOn, 1),
            logarithmic("highCut", "High cut", 200, 20000, 6000, "Hz"),
            percent("mix", "Mix", 0.3f) } },
        { "filter", "Filter", "Resonant filter with an LFO.", Kind::effect, {
            choice("mode", "Mode", { "Low-pass", "Band-pass", "High-pass" }, 0),
            logarithmic("cutoff", "Cutoff", 20, 20000, 2000, "Hz"),
            percent("resonance", "Resonance", 0.3f),
            logarithmic("lfoRate", "LFO rate", 0.05f, 20, 0.5f, "Hz"),
            linear("lfoDepth", "LFO depth", 0, 4, 0, "oct"),
            percent("drive", "Drive", 0) } },
        { "chorus", "Chorus", "Widens and thickens a sound.", Kind::effect, {
            logarithmic("rate", "Rate", 0.05f, 10, 0.8f, "Hz"),
            percent("depth", "Depth", 0.3f),
            linear("centre", "Delay", 1, 50, 8, "ms"),
            linear("feedback", "Feedback", -0.9f, 0.9f, 0, "%"),
            percent("mix", "Mix", 0.5f) } },
        { "saturator", "Saturator", "Warm harmonic distortion.", Kind::effect, {
            linear("drive", "Drive", 0, 36, 6, "dB"),
            logarithmic("tone", "Tone", 500, 20000, 16000, "Hz"),
            linear("output", "Output", -24, 12, 0, "dB"),
            percent("mix", "Mix", 1) } },
        { "slicer", "Slicer", "Cuts a loop into pieces and plays them from C5 upwards.", Kind::instrument, {
            linear("gain", "Gain", -24, 24, 0, "dB"),
            choice("mode", "Cut at", { "Hits", "Equal" }, 0),
            percent("sensitivity", "Sensitivity", 0.75f),
            integer("parts", "Parts", 1, 64, 16),
            linear("tune", "Tune", -24, 24, 0, "st"),
            logarithmic("attack", "Attack", 0.1f, 500, 0.1f, "ms"),
            logarithmic("release", "Release", 1, 2000, 20, "ms"),
            choice("gate", "Stop at note end", offOn, 0),
            choice("reverse", "Reverse", offOn, 0) } },
        { "fm", "Crystal FM", "Bells, electric pianos and glass, from three sines.", Kind::instrument, {
            choice("algorithm", "Routing", { "B+C > A", "C > B > A", "B > A, C" }, 0),
            linear("spread", "Spread", 0, 40, 6, "ct"),
            percent("touch", "Touch", 0.6f),
            linear("gain", "Gain", -24, 12, 0, "dB"),
            logarithmic("ratioB", "B ratio", 0.25f, 16, 1, "x"),
            percent("amountB", "B amount", 0.35f),
            logarithmic("decayB", "B decay", 1, 20000, 1500, "ms"),
            percent("sustainB", "B sustain", 0.2f),
            logarithmic("ratioC", "C ratio", 0.25f, 16, 14, "x"),
            percent("amountC", "C amount", 0.2f),
            logarithmic("decayC", "C decay", 1, 20000, 250, "ms"),
            percent("sustainC", "C sustain", 0),
            percent("feedback", "Feedback", 0),
            logarithmic("attack", "Attack", 0.5f, 10000, 1, "ms"),
            logarithmic("decay", "Decay", 1, 20000, 4000, "ms"),
            percent("sustain", "Sustain", 0),
            logarithmic("release", "Release", 1, 10000, 300, "ms"),
            logarithmic("lfoRate", "LFO rate", 0.05f, 20, 4, "Hz"),
            linear("lfoPitch", "LFO pitch", 0, 100, 0, "ct"),
            percent("tremolo", "Tremolo", 0),
            choice("mono", "Mono", offOn, 0),
            glideTime() } },
        { "stereo", "Stereo Tool", "Volume, width and channels.", Kind::effect, {
            linear("gain", "Gain", -36, 24, 0, "dB"),
            linear("width", "Width", 0, 2, 1, "%"),
            logarithmic("monoBelow", "Mono below", 20, 500, 20, "Hz"),
            choice("swap", "Swap sides", offOn, 0),
            choice("invert", "Invert right", offOn, 0) } },
        { "phaser", "Phaser", "Moving notches for pads, keys and guitars.", Kind::effect, {
            logarithmic("rate", "Rate", 0.02f, 10, 0.3f, "Hz"),
            percent("depth", "Depth", 0.6f),
            logarithmic("centre", "Centre", 100, 8000, 900, "Hz"),
            choice("stages", "Stages", { "4", "6", "8", "12" }, 1),
            linear("feedback", "Feedback", -0.9f, 0.9f, 0.3f, "%"),
            percent("spread", "Spread", 0.5f),
            percent("mix", "Mix", 1) } },
        { "lofi", "Lo-Fi", "Fewer bits and a lower sample rate.", Kind::effect, {
            linear("bits", "Bits", 1, 16, 10),
            logarithmic("rate", "Sample rate", 200, 48000, 14000, "Hz"),
            linear("drive", "Drive", 0, 36, 0, "dB"),
            percent("mix", "Mix", 1) } },
        { "gate", "Gate", "Silences what is below a level.", Kind::effect, {
            linear("threshold", "Threshold", -80, 0, -40, "dB"),
            linear("range", "Range", 0, 90, 60, "dB"),
            logarithmic("attack", "Attack", 0.1f, 100, 1, "ms"),
            logarithmic("hold", "Hold", 1, 1000, 40, "ms"),
            logarithmic("release", "Release", 5, 2000, 120, "ms") } },
    };

    jassert(types[0].params.size() == sampler::count && types[1].params.size() == synth::count);
    jassert(types[2].params.size() == eq::count && types[3].params.size() == compressor::count);
    jassert(types[4].params.size() == limiter::count && types[5].params.size() == reverb::count);
    jassert(types[6].params.size() == delay::count && types[7].params.size() == filter::count);
    jassert(types[8].params.size() == chorus::count && types[9].params.size() == saturator::count);
    jassert(types[10].params.size() == slicer::count && types[11].params.size() == fm::count);
    jassert(types[12].params.size() == stereo::count && types[13].params.size() == phaser::count);
    jassert(types[14].params.size() == lofi::count && types[15].params.size() == gate::count);
    return types;
}

} // namespace

const std::vector<DeviceType>& deviceTypes() {
    static const auto types = createTypes();
    return types;
}

const DeviceType* findDeviceType(const juce::String& id) {
    for (const auto& type : deviceTypes())
        if (type.id == id)
            return &type;
    return nullptr;
}

const ParamSpec& volumeSpec() {
    static const auto spec = linear("volume", "Volume", 0, maxVolume, 0.8f);
    return spec;
}
const ParamSpec& panSpec() {
    static const auto spec = linear("pan", "Panning", -1, 1, 0);
    return spec;
}
const ParamSpec& pitchSpec() {
    static const auto spec = linear("pitch", "Pitch", -24, 24, 0, "st");
    return spec;
}
const ParamSpec& pluginParamSpec() {
    static const auto spec = percent("plugin", "Plugin parameter", 0.5f);
    return spec;
}

const ParamSpec& tempoSpec() {
    static const auto spec = linear("bpm", "Tempo", 20, 400, 120, "BPM");
    return spec;
}

} // namespace sonarium
