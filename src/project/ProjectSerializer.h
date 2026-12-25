#pragma once

#include "core/Model.h"

namespace sonarium {

/** Converts projects to and from the `.sonarium` JSON format (docs/PROJECT_FORMAT.md). */
namespace ProjectSerializer {

constexpr int currentVersion = 1;

juce::var toVar(const Project&);
/** Reads any supported version. Dangling references are repaired rather than rejected. */
juce::Result fromVar(const juce::var&, Project&);

juce::String toJson(const Project&);
juce::Result fromJson(const juce::String&, Project&);

} // namespace ProjectSerializer
} // namespace sonarium
