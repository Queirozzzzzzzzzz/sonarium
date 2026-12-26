#pragma once

#include "vocals/Generation.h"

namespace sonarium {

/** The audio.cpp library, loaded while running. Only the second process uses it, and nothing else knows its interface. */
class AudioCpp {
public:
    struct Failure { Generation::Outcome outcome = Generation::Outcome::failed; juce::String message; };

    AudioCpp();
    ~AudioCpp();

    std::optional<Failure> open(const GenerationJob&);
    /** Writes the target and its information, both only when complete. */
    std::optional<Failure> run(const GenerationRequest&);

private:
    struct Library;
    std::unique_ptr<Library> library;
};

} // namespace sonarium
