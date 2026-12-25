#include "audio/plugins/PluginHost.h"

#include "project/FactoryContent.h"

namespace sonarium {

// ---- HostedPlugin ---------------------------------------------------------------------------

HostedPlugin::HostedPlugin(std::unique_ptr<juce::AudioPluginInstance> p, const juce::String& savedState, bool offline)
    : instance(std::move(p)), automated((size_t) instance->getParameters().size()) {
    for (auto& value : automated)
        value = -1.0f;
    // Stereo in and out; other busses off where the plugin allows it
    auto layout = instance->getBusesLayout();
    for (auto* busses : { &layout.inputBuses, &layout.outputBuses })
        for (int i = 0; i < busses->size(); ++i)
            busses->getReference(i) = i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
    if (! instance->setBusesLayout(layout)) {
        layout = instance->getBusesLayout();
        if (! layout.outputBuses.isEmpty())
            layout.outputBuses.getReference(0) = juce::AudioChannelSet::stereo();
        instance->setBusesLayout(layout);
    }
    instance->setNonRealtime(offline);
    instance->setPlayHead(&playHead);
    const auto read = [this] {
        juce::MemoryBlock data;
        instance->getStateInformation(data);
        return data.toBase64Encoding();
    };
    initialState = read();
    if (savedState.isNotEmpty())
        applyState(savedState);
    midi.ensureSize(65536);
    instance->addListener(this);
}

HostedPlugin::~HostedPlugin() {
    instance->removeListener(this);
    instance->setPlayHead(nullptr);
    instance->releaseResources();
}

void HostedPlugin::prepare(double sampleRate) {
    const juce::SpinLock::ScopedLockType guard(lock);
    rate = sampleRate;
    instance->releaseResources();
    instance->setRateAndBufferSizeDetails(sampleRate, maxBlockSize);
    instance->prepareToPlay(sampleRate, maxBlockSize);
    work.setSize(std::max({ 2, instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels() }), maxBlockSize);
    activeTag.fill(0);
    wheel = centredWheel;
    ignoreChangesUntil = juce::Time::getMillisecondCounter() + 500;
}

juce::String HostedPlugin::captureState(bool immediately) {
    // A moment of rest first: the plugin's audio side learns of a change with the next block, and
    // reading the state of a large plugin while a knob turns would be slow.
    const auto time = juce::Time::getMillisecondCounter();
    if (! changed || time < ignoreChangesUntil || (! immediately && time - changedAt < 150))
        return state;
    changed = false;
    juce::MemoryBlock data;
    instance->getStateInformation(data);
    const auto now = data.toBase64Encoding();
    if (state.isNotEmpty() || now != initialState)
        state = now;
    return state;
}

void HostedPlugin::applyState(const juce::String& newState) {
    juce::MemoryBlock data;
    if (! data.fromBase64Encoding(newState.isNotEmpty() ? newState : initialState))
        return;
    {
        const juce::SpinLock::ScopedLockType guard(lock);
        instance->setStateInformation(data.getData(), (int) data.getSize());
    }
    state = newState;
    // Plugins report the change they were just told about, sometimes a little later
    changed = false;
    ignoreChangesUntil = juce::Time::getMillisecondCounter() + 500;
}

std::vector<HostedPlugin::Parameter> HostedPlugin::automatableParameters() const {
    std::vector<Parameter> result;
    for (int i = 0; i < instance->getParameters().size(); ++i)
        if (const auto* p = instance->getHostedParameter(i); p != nullptr && p->isAutomatable() && p->getName(64).isNotEmpty())
            result.push_back({ i, pluginParamPrefix + p->getParameterID(), p->getName(64) });
    return result;
}

int HostedPlugin::parameterIndex(const juce::String& id) const {
    for (int i = 0; i < instance->getParameters().size(); ++i)
        if (const auto* p = instance->getHostedParameter(i); p != nullptr && p->getParameterID() == id)
            return i;
    return -1;
}

float HostedPlugin::parameterValue(int index) const {
    const auto* p = instance->getHostedParameter(index);
    return p != nullptr ? p->getValue() : 0.0f;
}

void HostedPlugin::setParameter(int index, float value) noexcept {
    auto& last = automated[(size_t) index];
    if (juce::exactlyEqual(last.load(std::memory_order_relaxed), value))
        return;
    last = value;
    instance->getParameters().getUnchecked(index)->setValue(value);
}

void HostedPlugin::audioProcessorParameterChanged(juce::AudioProcessor*, int index, float value) {
    // Plugins echo automation; only what the user moves belongs in the project.
    if (index >= 0 && index < (int) automated.size()) {
        if (const float last = automated[(size_t) index]; last >= 0.0f && std::abs(last - value) < 0.02f)
            return;
        moved = index;
    }
    noteChange();
}

void HostedPlugin::process(juce::AudioBuffer<float>& audio, int numSamples, std::span<const NoteEvent> events, const ProcessContext& context) noexcept {
    const juce::SpinLock::ScopedTryLockType guard(lock);
    if (! guard.isLocked()) {
        audio.clear(0, numSamples);
        return;
    }
    midi.clear();
    if (stopRequested.exchange(false))
        for (int key = 0; key < 128; ++key)
            if (std::exchange(activeTag[(size_t) key], 0) != 0)
                midi.addEvent(juce::MidiMessage::noteOff(1, key), 0);
    // Two semitones each way is what nearly every plugin expects of the wheel
    if (const int now = juce::jlimit(0, 16383, centredWheel + juce::roundToInt(context.pitch / 2.0f * 8192.0f)); now != std::exchange(wheel, now))
        midi.addEvent(juce::MidiMessage::pitchWheel(1, now), 0);
    for (const auto& e : events) {
        if (e.cut) {
            for (int key = 0; key < 128; ++key)
                if (std::exchange(activeTag[(size_t) key], 0) != 0)
                    midi.addEvent(juce::MidiMessage::noteOff(1, key), e.offset);
            continue;
        }
        if (e.key < 0 || e.key > 127)
            continue;
        auto& tag = activeTag[(size_t) e.key];
        if (e.on) {
            if (tag != 0) // the same key again: end the earlier note first
                midi.addEvent(juce::MidiMessage::noteOff(1, e.key), e.offset);
            midi.addEvent(juce::MidiMessage::noteOn(1, e.key, juce::jlimit(0.01f, 1.0f, e.velocity)), e.offset);
            tag = e.tag;
        } else if (tag == e.tag) {
            midi.addEvent(juce::MidiMessage::noteOff(1, e.key), e.offset);
            tag = 0;
        }
    }

    const double beats = context.songTicks / ticksPerBeat;
    playHead.position.setBpm(context.bpm);
    playHead.position.setIsPlaying(context.playing);
    playHead.position.setPpqPosition(beats);
    playHead.position.setTimeInSeconds(beats * 60.0 / context.bpm);
    playHead.position.setTimeInSamples((juce::int64) (beats * 60.0 / context.bpm * rate));

    const int inputs = instance->getTotalNumInputChannels(), outputs = instance->getTotalNumOutputChannels();
    for (int c = 0; c < work.getNumChannels(); ++c)
        if (c < std::min(2, inputs))
            work.copyFrom(c, 0, audio, c, 0, numSamples);
        else
            work.clear(c, 0, numSamples);
    juce::AudioBuffer<float> view(work.getArrayOfWritePointers(), work.getNumChannels(), numSamples);
    if (! instance->isSuspended())
        instance->processBlock(view, midi);
    for (int c = 0; c < 2; ++c)
        if (outputs > 0)
            audio.copyFrom(c, 0, work, std::min(c, outputs - 1), 0, numSamples);
    if (! isFinite(audio, numSamples))
        audio.clear(0, numSamples); // or it would stay in the filters of the effects behind
}

namespace {

struct PluginInstrument : Instrument {
    explicit PluginInstrument(std::shared_ptr<HostedPlugin> p) : plugin(std::move(p)) {}
    void prepare(double sampleRate) override { plugin->prepare(sampleRate); }
    void process(juce::AudioBuffer<float>& output, int numSamples, std::span<const NoteEvent> events, const ProcessContext& context) override {
        sound.clear(0, numSamples);
        plugin->process(sound, numSamples, events, context);
        for (int c = 0; c < 2; ++c)
            output.addFrom(c, 0, sound, c, 0, numSamples);
    }
    void stopNotes(bool) override { plugin->stopNotes(); }
    int parameterIndex(const juce::String& id) const override { return plugin->parameterIndex(id); }
    void setParameter(int index, float value) noexcept override { plugin->setParameter(index, value); }
    int latency() const override { return plugin->processor().getLatencySamples(); }
    std::shared_ptr<HostedPlugin> plugin;
    juce::AudioBuffer<float> sound { 2, maxBlockSize };
};

struct PluginEffect : Effect {
    explicit PluginEffect(std::shared_ptr<HostedPlugin> p) : plugin(std::move(p)) {}
    void prepare(double sampleRate) override { plugin->prepare(sampleRate); }
    void process(juce::AudioBuffer<float>& audio, int numSamples, const ProcessContext& context) override { plugin->process(audio, numSamples, {}, context); }
    void reset() override { plugin->stopNotes(); }
    int parameterIndex(const juce::String& id) const override { return plugin->parameterIndex(id); }
    void setParameter(int index, float value) noexcept override { plugin->setParameter(index, value); }
    int latency() const override { return plugin->processor().getLatencySamples(); }
    std::shared_ptr<HostedPlugin> plugin;
};

} // namespace

// ---- Scanning -------------------------------------------------------------------------------

static const juce::String scanArgument = "--scan-plugin";

std::optional<int> PluginHost::runScanProcess(const juce::StringArray& arguments) {
    const int at = arguments.indexOf(scanArgument);
    if (at < 0 || at + 2 >= arguments.size())
        return {};
    juce::OwnedArray<juce::PluginDescription> found;
    juce::VST3PluginFormat vst3;
    vst3.findAllTypesForFile(found, arguments[at + 1].unquoted());
    juce::XmlElement xml("PLUGINS");
    for (const auto* d : found)
        xml.addChildElement(d->createXml().release());
    return xml.writeTo(juce::File(arguments[at + 2].unquoted())) ? 0 : 1;
}

class PluginHost::Scanner : public juce::Thread {
public:
    Scanner(PluginHost& h, juce::StringArray searched, bool all) : Thread("Plugin scan"), host(&h), folders(std::move(searched)) {
        if (! all)
            skipped = h.known.getBlacklistedFiles();
        for (const auto& d : h.known.getTypes())
            seen[d.fileOrIdentifier] = d.lastFileModTime;
    }
    void run() override {
        report("Looking for plugins...", false);
        juce::FileSearchPath path;
        for (const auto& f : folders)
            path.add(juce::File(f));
        const auto files = juce::VST3PluginFormat().searchPathsForPlugins(path, true, false);
        int added = 0, failed = 0;
        for (int i = 0; i < files.size() && ! threadShouldExit(); ++i) {
            const auto& file = files[i];
            const auto earlier = seen.find(file);
            if (skipped.contains(file) || (earlier != seen.end() && earlier->second == juce::File(file).getLastModificationTime()))
                continue;
            report("Checking " + juce::File(file).getFileNameWithoutExtension() + " (" + juce::String(i + 1) + " of " + juce::String(files.size()) + ")", false);
            const auto result = examine(file);
            if (threadShouldExit())
                break;
            if (! result) {
                report("Could not start the scan. Windows or a virus scanner may be blocking it", true);
                return;
            }
            (result->empty() ? failed : added) += result->empty() ? 1 : (int) result->size();
            juce::MessageManager::callAsync([target = host, file, types = *result] {
                if (target == nullptr)
                    return;
                for (const auto& old : target->known.getTypes())
                    if (old.fileOrIdentifier == file)
                        target->known.removeType(old);
                target->known.removeFromBlacklist(file);
                for (const auto& d : types)
                    target->known.addType(d);
                if (types.empty())
                    target->known.addToBlacklist(file);
                target->saveList();
                target->sendChangeMessage();
            });
        }
        auto text = files.isEmpty() ? juce::String("No VST3 plugins were found") : added == 0 && failed == 0 ? juce::String("No new plugins") : "Added " + juce::String(added) + (added == 1 ? " plugin" : " plugins");
        if (failed > 0)
            text += ". " + juce::String(failed) + (failed == 1 ? " file" : " files") + " did not load";
        report(text, true);
    }

private:
    /** The plugins in a file (none if it is faulty), or nothing if the second process cannot run. */
    std::optional<std::vector<juce::PluginDescription>> examine(const juce::String& file) {
        const juce::TemporaryFile output(".xml");
        juce::ChildProcess process;
        const auto program = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
        if (! process.start(juce::StringArray { program, scanArgument, file, output.getFile().getFullPathName() }, 0))
            return {};
        for (int waited = 0; process.isRunning(); waited += 50) {
            if (waited > 60000 || threadShouldExit()) {
                process.kill();
                return std::vector<juce::PluginDescription> {};
            }
            wait(50);
        }
        std::vector<juce::PluginDescription> found;
        if (const auto xml = juce::parseXML(output.getFile()))
            for (const auto* child : xml->getChildIterator()) {
                juce::PluginDescription d;
                if (d.loadFromXml(*child))
                    found.push_back(d);
            }
        return found;
    }
    void report(const juce::String& text, bool finished) {
        juce::MessageManager::callAsync([target = host, text, finished, self = this] {
            if (target == nullptr || target->scanner.get() != self) // cancelled meanwhile
                return;
            target->status = text;
            if (finished) {
                target->scanner->stopThread(5000); // it has nothing left to do
                target->scanner.reset();
            }
            target->sendChangeMessage();
        });
    }

    juce::WeakReference<PluginHost> host;
    juce::StringArray folders, skipped;
    std::map<juce::String, juce::Time> seen;
};

PluginHost::PluginHost() {
    if (const auto xml = juce::parseXML(listFile()))
        known.recreateFromXml(*xml);
}

PluginHost::~PluginHost() { cancelScan(); }

juce::File PluginHost::listFile() const { return appDataFolder().getChildFile("plugins.xml"); }

void PluginHost::saveList() {
    if (const auto xml = known.createXml())
        xml->writeTo(listFile());
}

std::vector<juce::PluginDescription> PluginHost::installed() const {
    const auto types = known.getTypes();
    std::vector<juce::PluginDescription> result(types.begin(), types.end());
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.name.compareIgnoreCase(b.name) < 0; });
    return result;
}

juce::StringArray PluginHost::defaultFolders() {
    juce::StringArray result;
    const auto path = juce::VST3PluginFormat().getDefaultLocationsToSearch();
    for (int i = 0; i < path.getNumPaths(); ++i)
        result.add(path[i].getFullPathName());
    return result;
}

void PluginHost::scan(const juce::StringArray& extraFolders, bool everything) {
    if (isScanning())
        return;
    auto folders = defaultFolders();
    folders.mergeArray(extraFolders, true);
    scanner = std::make_unique<Scanner>(*this, folders, everything);
    scanner->startThread(juce::Thread::Priority::low);
    status = "Looking for plugins...";
    sendChangeMessage();
}

void PluginHost::cancelScan() {
    if (scanner == nullptr)
        return;
    scanner->stopThread(10000);
    scanner.reset();
    status = "Scan stopped";
    sendChangeMessage();
}

bool PluginHost::isScanning() const { return scanner != nullptr; }
juce::String PluginHost::scanStatus() const { return status; }

// ---- Loading --------------------------------------------------------------------------------

std::unique_ptr<juce::PluginDescription> PluginHost::describe(const juce::String& pluginId) const {
    if (auto exact = known.getTypeForIdentifierString(pluginId))
        return exact;
    // Identifiers contain a hash of the file's path, which differs on another computer.
    for (const auto& type : known.getTypes())
        if (pluginId.startsWith(type.pluginFormatName + "-" + type.name + "-") && pluginId.endsWithIgnoreCase("-" + juce::String::toHexString(type.uniqueId)))
            return std::make_unique<juce::PluginDescription>(type);
    return {};
}

std::shared_ptr<HostedPlugin> PluginHost::load(const Device& device, double sampleRate, bool offline) {
    const auto description = describe(device.pluginId);
    if (description == nullptr)
        return {};
    juce::String error;
    auto instance = format.createInstanceFromDescription(*description, sampleRate, maxBlockSize, error);
    if (instance == nullptr || std::max(instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels()) > 32)
        return {};
    return std::make_shared<HostedPlugin>(std::move(instance), device.pluginState, offline);
}

std::shared_ptr<HostedPlugin> PluginHost::loadLive(const Device& device, double sampleRate) {
    if (const auto found = find(device.id)) // the sample rate changed: keep the plugin and its window
        return found;
    auto plugin = load(device, sampleRate, false);
    if (plugin != nullptr)
        loaded[device.id] = plugin;
    return plugin;
}

template <typename Wrapper, typename Base>
static std::unique_ptr<Base> wrap(std::shared_ptr<HostedPlugin> plugin) {
    if (plugin == nullptr)
        return {};
    return std::make_unique<Wrapper>(std::move(plugin));
}

std::unique_ptr<Instrument> PluginHost::createPluginInstrument(const Device& d, double rate) { return wrap<PluginInstrument, Instrument>(loadLive(d, rate)); }
std::unique_ptr<Effect> PluginHost::createPluginEffect(const Device& d, double rate) { return wrap<PluginEffect, Effect>(loadLive(d, rate)); }
std::unique_ptr<Instrument> PluginHost::Offline::createPluginInstrument(const Device& d, double rate) { return wrap<PluginInstrument, Instrument>(host.load(d, rate, true)); }
std::unique_ptr<Effect> PluginHost::Offline::createPluginEffect(const Device& d, double rate) { return wrap<PluginEffect, Effect>(host.load(d, rate, true)); }

std::shared_ptr<HostedPlugin> PluginHost::find(Id device) const {
    const auto found = loaded.find(device);
    return found != loaded.end() ? found->second : nullptr;
}

void PluginHost::follow(const Project& project) {
    for (auto it = loaded.begin(); it != loaded.end();) {
        const auto* device = project.findDevice(it->first);
        if (device == nullptr) {
            it = loaded.erase(it);
            continue;
        }
        if (device->pluginState != it->second->knownState())
            it->second->applyState(device->pluginState);
        ++it;
    }
}

int PluginHost::totalLatency() const {
    int total = 0;
    for (const auto& [id, plugin] : loaded)
        total += plugin->processor().getLatencySamples();
    return total;
}

std::vector<std::pair<Id, juce::String>> PluginHost::takeChangedStates(bool immediately) {
    std::vector<std::pair<Id, juce::String>> result;
    for (const auto& [id, plugin] : loaded) {
        const auto before = plugin->knownState();
        if (auto now = plugin->captureState(immediately); now != before)
            result.emplace_back(id, std::move(now));
    }
    return result;
}

template <typename Test>
static juce::StringArray pluginsWhere(const Project& project, const Test& test) {
    juce::StringArray result;
    const auto check = [&](const Device& d) {
        if (d.isPlugin() && test(d))
            result.addIfNotAlreadyThere(d.pluginName.isNotEmpty() ? d.pluginName : d.pluginId);
    };
    for (const auto& c : project.channels)
        check(c.instrument);
    for (const auto& t : project.mixer)
        for (const auto& e : t.effects)
            check(e);
    return result;
}

juce::StringArray PluginHost::missing(const Project& p) const { return pluginsWhere(p, [this](const Device& d) { return find(d.id) == nullptr; }); }
juce::StringArray PluginHost::notInstalled(const Project& p) const {
    return pluginsWhere(p, [this](const Device& d) { return describe(d.pluginId) == nullptr; });
}

} // namespace sonarium
