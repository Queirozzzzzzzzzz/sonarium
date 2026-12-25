#include "audio/Processors.h"

#include "audio/effects/Effects.h"
#include "audio/instruments/FmSynth.h"
#include "audio/instruments/Sampler.h"
#include "audio/instruments/Slicer.h"
#include "audio/instruments/Synth.h"

namespace sonarium {

std::unique_ptr<Instrument> createInstrument(const juce::String& type) {
    if (type == "sampler") return std::make_unique<Sampler>();
    if (type == "slicer") return std::make_unique<Slicer>();
    if (type == "synth") return std::make_unique<Synth>();
    if (type == "fm") return std::make_unique<FmSynth>();
    return {};
}

std::unique_ptr<Effect> createEffect(const juce::String& type) {
    if (type == "eq") return createEqualizer();
    if (type == "compressor") return createCompressor();
    if (type == "limiter") return createLimiter();
    if (type == "reverb") return createReverb();
    if (type == "delay") return createDelay();
    if (type == "filter") return createFilter();
    if (type == "chorus") return createChorus();
    if (type == "saturator") return createSaturator();
    return {};
}

} // namespace sonarium
