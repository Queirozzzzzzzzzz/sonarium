#pragma once

#include "vocals/Catalogue.h"
#include "vocals/Delivery.h"
#include "vocals/Generation.h"
#include "vocals/Hardware.h"
#include "vocals/VocalEngine.h"

#include <mutex>
#include <thread>

namespace sonarium {

/** How to calculate. Belongs to the computer, never to a project. */
struct VocalSettings {
    enum class Quality { automatic, draft, balanced, high };
    juce::String backend = "auto"; // auto, cpu, vulkan or cuda
    Quality quality = Quality::automatic;

    static const juce::StringArray& qualityNames(); // in the order of Quality
    static const juce::StringArray& backendNames(); // auto, cpu, vulkan, cuda
    static juce::String describe(const juce::String& backend);
};

/** Settings and hardware put together: which files do the work and how hard. */
struct VocalSetup {
    juce::String backend;
    juce::File runtime, speechRuntime;
    juce::String speechBackend;      // Kokoro may have to use the processor
    const Catalogue::Pack* singer = nullptr; // for soulx
    const Catalogue::Pack* speaker = nullptr;
    int steps = 16;
    VocalSettings::Quality quality = VocalSettings::Quality::balanced;

    /** Whether all files are there that an engine needs. */
    static bool isInstalled(const juce::String& engine);
    /** Fails before anything is loaded if something is missing or memory is short, and says what would help. */
    static juce::Result choose(const VocalSettings&, const Hardware&, const juce::String& engine, VocalSetup&);
};

/** Makes the audio of phrases in the background. Everything that is finished stays in a cache, so that an interrupted
    or repeated job continues where it was. */
class VocalRenderer {
public:
    struct Take {
        Id phrase = 0;
        juce::File file;
        double seconds = 0.0;
        juce::String made;       // fingerprint of the phrase it was made from
        bool fromCache = false;
    };
    struct Status {
        int total = 0, done = 0;
        juce::String text;       // what is happening
        double progress = 0.0;   // 0..1, partly estimated
        bool finished = false;
        juce::Result result = juce::Result::ok();
        double workSeconds = 0.0, audioSeconds = 0.0; // of what was not in the cache
        juce::int64 peakMemory = 0;
    };

    using Runner = std::function<Generation::Result(const GenerationJob&, const std::function<void(int)>&, const std::function<bool()>&)>;

    /** Starts at once. The project is copied. `runner` replaces the second process in tests. */
    VocalRenderer(const Project&, const std::vector<Id>& phrases, const VocalSettings&, Runner runner = Generation::run, const Hardware& = Hardware::detect());
    ~VocalRenderer(); // cancels

    void cancel() { cancelled = true; }
    Status status() const;
    /** Takes finished since the last call. */
    std::vector<Take> collect();

    static juce::File cacheFolder();
    /** Deletes what was not used for longest until the rest fits. */
    static void trimCache(juce::int64 maxBytes);
    static constexpr juce::int64 cacheLimit = (juce::int64) 2 << 30;

private:
    struct Part;
    void run();
    juce::Result work();
    juce::Result renderEngine(const juce::String& engine, std::vector<Part>&);
    juce::Result testGraphics(VocalSetup&, const GenerationRequest& example);
    juce::Result generate(const GenerationJob&, const std::function<void(int)>& finished);
    void say(const juce::String&);
    void deliver(Part&, bool fromCache);

    Project project;
    std::vector<Id> wanted;
    VocalSettings settings;
    Hardware hardware;
    Runner runner;
    std::atomic<bool> cancelled { false };
    mutable std::mutex lock;
    Status state;
    std::vector<Take> takes;
    juce::int64 stepStarted = 0;  // for the estimate within a phrase
    double stepSeconds = 0.0;
    std::thread thread;
};

} // namespace sonarium
