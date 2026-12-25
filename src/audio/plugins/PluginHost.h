#pragma once

#include "audio/RenderPlan.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace sonarium {

/** One loaded VST3 plugin, shared by the engine, its window and the host. */
class HostedPlugin : private juce::AudioProcessorListener {
public:
    HostedPlugin(std::unique_ptr<juce::AudioPluginInstance>, const juce::String& state, bool offline);
    ~HostedPlugin() override;

    juce::AudioPluginInstance& processor() { return *instance; }

    // ---- Message thread ----
    void prepare(double sampleRate);
    /** The state as text, or the last known one while nothing changed. */
    juce::String captureState(bool immediately);
    void applyState(const juce::String&);
    const juce::String& knownState() const { return state; }

    struct Parameter { int index; juce::String id, name; };
    std::vector<Parameter> automatableParameters() const; // `id` as used by automation
    /** The parameter that was moved last in the plugin's window, or -1. */
    int lastMoved() const { return moved; }
    int parameterIndex(const juce::String& id) const;
    float parameterValue(int index) const;

    // ---- Audio thread ----
    /** Runs the plugin in place on a stereo signal. */
    void process(juce::AudioBuffer<float>& audio, int numSamples, std::span<const NoteEvent>, const ProcessContext&) noexcept;
    void setParameter(int index, float value) noexcept;
    void stopNotes() noexcept { stopRequested = true; }

private:
    void audioProcessorParameterChanged(juce::AudioProcessor*, int index, float) override;
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override { noteChange(); }
    void noteChange() { changedAt = juce::Time::getMillisecondCounter(); changed = true; }

    struct PlayHead : juce::AudioPlayHead {
        juce::Optional<PositionInfo> getPosition() const override { return position; }
        PositionInfo position;
    };

    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::String state, initialState;
    std::atomic<bool> changed { false };
    std::atomic<juce::uint32> changedAt { 0 };
    juce::uint32 ignoreChangesUntil = 0;

    juce::SpinLock lock; // the audio thread only ever tries it
    PlayHead playHead;
    juce::AudioBuffer<float> work;
    juce::MidiBuffer midi;
    std::array<int, 128> activeTag {}; // 0 when the key is up
    static constexpr int centredWheel = 8192;
    int wheel = centredWheel;
    double rate = 44100.0;
    std::atomic<bool> stopRequested { false };
    std::atomic<int> moved { -1 };
    std::vector<std::atomic<float>> automated; // by parameter: the value automation set last, or -1
};

/** Finds, loads and keeps VST3 plugins.

    Each plugin file is examined by a second process, so that a faulty one cannot take the program
    down; files that crash, hang or do not load are remembered and skipped. Message thread only. */
class PluginHost : public PluginProvider, public juce::ChangeBroadcaster {
public:
    PluginHost();
    ~PluginHost() override;

    // ---- Installed plugins ----
    std::vector<juce::PluginDescription> installed() const;
    juce::StringArray failedFiles() const { return known.getBlacklistedFiles(); }
    static juce::StringArray defaultFolders();
    /** Looks for new or changed plugins; with `everything`, also for those that failed before. */
    void scan(const juce::StringArray& extraFolders, bool everything);
    void cancelScan();
    bool isScanning() const;
    /** What the scan is doing, or its outcome. */
    juce::String scanStatus() const;
    /** Handles the command line of the second process: returns its exit code, or nothing if the
        arguments are not for it. */
    static std::optional<int> runScanProcess(const juce::StringArray& arguments);

    // ---- Loaded plugins ----
    std::unique_ptr<Instrument> createPluginInstrument(const Device&, double sampleRate) override;
    std::unique_ptr<Effect> createPluginEffect(const Device&, double sampleRate) override;
    std::shared_ptr<HostedPlugin> find(Id device) const;
    /** Unloads what the project no longer uses and applies states changed by undo. */
    void follow(const Project&);
    /** Unloads everything, before another project opens. */
    void unloadAll() { loaded.clear(); }
    /** Devices whose plugin changed since the last call, with their new state. */
    std::vector<std::pair<Id, juce::String>> takeChangedStates(bool immediately);
    /** Changes when a plugin becomes faster or slower, which asks for a new render plan. */
    int totalLatency() const;
    /** Names of the plugins a project uses that could not be loaded. */
    juce::StringArray missing(const Project&) const;
    /** The same for a project that is not open, by what the last scan found. */
    juce::StringArray notInstalled(const Project&) const;

    /** Creates separate instances for rendering to files. */
    PluginProvider& offline() { return offlineProvider; }

private:
    class Scanner;
    struct Offline : PluginProvider {
        explicit Offline(PluginHost& h) : host(h) {}
        std::unique_ptr<Instrument> createPluginInstrument(const Device& d, double rate) override;
        std::unique_ptr<Effect> createPluginEffect(const Device& d, double rate) override;
        PluginHost& host;
    };

    /** The installed plugin with this identifier, also when its file has moved. */
    std::unique_ptr<juce::PluginDescription> describe(const juce::String& pluginId) const;
    std::shared_ptr<HostedPlugin> load(const Device&, double sampleRate, bool offline);
    std::shared_ptr<HostedPlugin> loadLive(const Device&, double sampleRate);
    juce::File listFile() const;
    void saveList();

    juce::VST3PluginFormat format;
    juce::KnownPluginList known;
    std::map<Id, std::shared_ptr<HostedPlugin>> loaded;
    std::unique_ptr<Scanner> scanner;
    juce::String status;
    Offline offlineProvider { *this };
    JUCE_DECLARE_WEAK_REFERENCEABLE(PluginHost)
};

} // namespace sonarium
