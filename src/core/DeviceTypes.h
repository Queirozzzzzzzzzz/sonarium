#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace sonarium {

/** Describes one parameter of a built-in instrument or effect.

    This table is the only definition of names, ranges and defaults. Commands, project files,
    automation, the editors and the DSP code all read it. */
struct ParamSpec {
    enum class Scale { linear, logarithmic, integer, choice };

    juce::String id, name;
    float min = 0.0f, max = 1.0f, defaultValue = 0.0f;
    juce::String unit;
    Scale scale = Scale::linear;
    juce::StringArray choices;

    float normalise(float value) const;
    float denormalise(float proportion) const;
    float constrain(float value) const;
    juce::String format(float value) const;
};

struct DeviceType {
    enum class Kind { instrument, effect };

    juce::String id, name, description;
    Kind kind;
    std::vector<ParamSpec> params;

    int indexOf(const juce::String& paramId) const;
    std::vector<float> defaults() const;
};

/** All built-in devices, in menu order. */
const std::vector<DeviceType>& deviceTypes();

/** Returns nullptr when the type is unknown. Hosted plugins use the type "plugin". */
const DeviceType* findDeviceType(const juce::String& id);

/** Parameters every channel and mixer track has, addressable by automation. */
const ParamSpec& volumeSpec();
const ParamSpec& panSpec();
/** Of a channel, in semitones. */
const ParamSpec& pitchSpec();
const ParamSpec& tempoSpec();
/** Any parameter of a hosted plugin, addressed as "plugin:<the plugin's own id>"; its values run from 0 to 1. */
const ParamSpec& pluginParamSpec();
inline const juce::String pluginParamPrefix = "plugin:";
/** The level of a mixer track's send is the parameter "send:" + the id of the track it goes to. */
inline juce::String sendParam(int target) { return "send:" + juce::String(target); }

constexpr float maxVolume = 1.4125375f; // +3 dB

// Parameter positions within each table; the DSP code indexes with these.
namespace sampler { enum { gain, root, tune, start, attack, decay, sustain, release, oneShot, reverse, cutoff, end, loop, loopStart, loopFade, mono, glide, count }; }
namespace fm {
enum { algorithm, spread, touch, gain, ratioB, amountB, decayB, sustainB, ratioC, amountC, decayC, sustainC, feedback,
       attack, decay, sustain, release, lfoRate, lfoPitch, tremolo, mono, glide, count };
}
namespace slicer { enum { gain, mode, sensitivity, parts, tune, attack, release, gate, reverse, count }; }
namespace synth {
enum { osc1Wave, osc1Octave, osc2Wave, osc2Octave, osc2Detune, oscMix, noise, unison, spread, cutoff, resonance,
       envAmount, filterAttack, filterDecay, filterSustain, filterRelease, attack, decay, sustain, release,
       lfoRate, lfoPitch, lfoCutoff, drive, gain, mono, glide, count };
}
namespace eq { enum { lowCut, lowFreq, lowGain, midFreq, midGain, midQ, highMidFreq, highMidGain, highMidQ, highFreq, highGain, highCut, count }; }
namespace compressor { enum { threshold, ratio, attack, release, makeup, mix, count }; }
namespace limiter { enum { gain, ceiling, release, count }; }
namespace reverb { enum { size, damping, width, preDelay, lowCut, mix, count }; }
namespace delay { enum { sync, division, time, feedback, pingPong, highCut, mix, count }; }
namespace filter { enum { mode, cutoff, resonance, lfoRate, lfoDepth, drive, count }; }
namespace chorus { enum { rate, depth, centre, feedback, mix, count }; }
namespace saturator { enum { drive, tone, output, mix, count }; }
namespace stereo { enum { gain, width, monoBelow, swap, invert, count }; }
namespace phaser { enum { rate, depth, centre, stages, feedback, spread, mix, count }; }
namespace lofi { enum { bits, rate, drive, mix, count }; }
namespace gate { enum { threshold, range, attack, hold, release, count }; }

} // namespace sonarium
