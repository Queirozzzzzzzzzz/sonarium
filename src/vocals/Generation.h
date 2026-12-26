#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace sonarium {

/** One thing for a model to make. It knows nothing about vocals, so that engines for whole songs can use it as well. */
struct GenerationRequest {
    juce::File target;                             // a WAV file; what else the model tells goes beside it as .json
    juce::String text, language;
    std::map<juce::String, juce::String> options;  // of the model
    std::map<juce::String, juce::StringArray> lists;
    juce::File voice;                              // reference audio, if the model needs it
};

/** Requests for the same model. */
struct GenerationJob {
    juce::File runtime;             // folder with audiocpp.dll
    juce::String backend = "cpu";   // cpu, vulkan or cuda
    int threads = 4;
    juce::File model;
    juce::String family, task;
    std::vector<GenerationRequest> requests;
};

/** What the model told about a file it made. */
struct GenerationInfo {
    struct Word { juce::String text; double start = 0.0, end = 0.0; }; // seconds
    std::vector<Word> words;
    double workSeconds = 0.0;
};

/** Runs jobs in a second process, so that a crash or a lack of memory only costs the job, and cancelling takes no time.
    Finished files stay when the rest fails or is cancelled. */
namespace Generation {

enum class Outcome { done, cancelled, outOfMemory, blocked, failed };
struct Result {
    Outcome outcome = Outcome::done;
    juce::String message;       // for people, unless done
    double loadSeconds = 0.0;
    juce::int64 peakMemory = 0; // bytes of the second process
};

/** Blocks, so not for the message thread. `finished` is called with the index of each request whose files are complete;
    `cancelled` is asked all the time. */
Result run(const GenerationJob&, const std::function<void(int)>& finished, const std::function<bool()>& cancelled);

std::optional<GenerationInfo> readInfo(const juce::File& target);
bool isFinished(const juce::File& target);

/** Does the work if this process was started for it. To be called at the start of every program that uses run(). */
std::optional<int> runWorkerProcess(const juce::StringArray& arguments);

} // namespace Generation
} // namespace sonarium
