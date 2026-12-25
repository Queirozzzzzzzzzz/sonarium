#pragma once

#include "audio/Processors.h"

namespace sonarium {

std::unique_ptr<Effect> createEqualizer();
std::unique_ptr<Effect> createFilter();
std::unique_ptr<Effect> createSaturator();
std::unique_ptr<Effect> createCompressor();
std::unique_ptr<Effect> createLimiter();
std::unique_ptr<Effect> createReverb();
std::unique_ptr<Effect> createDelay();
std::unique_ptr<Effect> createChorus();
std::unique_ptr<Effect> createStereoTool();
std::unique_ptr<Effect> createPhaser();
std::unique_ptr<Effect> createLoFi();
std::unique_ptr<Effect> createGate();

} // namespace sonarium
