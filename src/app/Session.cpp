#include "app/Session.h"

#include "ai/CommandScript.h"
#include "audio/Slices.h"
#include "project/FactoryContent.h"
#include "project/MidiFiles.h"
#include "project/ProjectFile.h"

namespace sonarium {

Session::Session()
    : engine([this](const juce::String& path, const SampleVariant& variant) { return library.get(path, variant); }, &pluginHost),
      host(engine, recorder), recovery(appDataFolder().getChildFile("Recovery")) {
    FactoryContent::unpack();
    store.addListener(this);
    library.addChangeListener(this);
    replaceProject(createDefaultProject(), {});
    startTimerHz(30);
}

Session::~Session() {
    stopTimer();
    host.close();
    recorder.stop();
    library.removeChangeListener(this);
    store.removeListener(this);
    recovery.clear();
}

// ---- Editing --------------------------------------------------------------------------------

CommandResult Session::run(const juce::String& name, const juce::var& args, const juce::String& mergeKey) {
    auto result = dispatcher.run(name, args, mergeKey);
    if (! result.ok())
        post(result.error(), true);
    return result;
}

void Session::storePluginStates(bool immediately) {
    if (store.inTransaction())
        return;
    const auto now = juce::Time::getMillisecondCounter();
    for (const auto& [device, state] : pluginHost.takeChangedStates(immediately)) {
        if (now - lastPluginChange > 1500)
            pluginGesture = newGesture();
        lastPluginChange = now;
        run("device.set", makeArgs({ { "device", device }, { "pluginState", state } }), pluginGesture + "-" + juce::String(device));
    }
}

void Session::undo() {
    storePluginStates();
    const auto label = store.undoLabel();
    if (store.undo())
        post("Undid: " + label);
}

void Session::redo() {
    storePluginStates();
    const auto label = store.redoLabel();
    if (store.redo())
        post("Redid: " + label);
}

void Session::post(const juce::String& message, bool isError) {
    listeners.call([&](Listener& l) { l.messagePosted(message, isError); });
}

void Session::projectChanged(const Project& before, const Project& now) {
    const auto oldPattern = pattern, oldChannel = channel, oldTrack = mixerTrack;
    validateSelection();
    playback.pattern = pattern;
    pluginHost.follow(now);
    engine.setProject(now);
    std::set<SampleLibrary::VariantKey> variants;
    for (const auto& clip : *now.clips)
        if (const auto* sample = clip.kind == ClipKind::audio ? now.findSample(clip.source) : nullptr)
            variants.insert({ sample->path, variantFor(now, clip) });
    library.keepVariants(variants);
    if (oldPattern != pattern)
        engine.setPlayback(playback);
    listeners.call([&](Listener& l) { l.projectChanged(before, now); });
    if (oldPattern != pattern || oldChannel != channel || oldTrack != mixerTrack)
        notifySelection();
}

// ---- Selection ------------------------------------------------------------------------------

void Session::validateSelection() {
    const auto& p = project();
    if (p.findPattern(pattern) == nullptr)
        pattern = p.patterns.front().id;
    if (p.findChannel(channel) == nullptr)
        channel = p.channels.empty() ? 0 : p.channels.front().id;
    if (p.findMixerTrack(mixerTrack) == nullptr)
        mixerTrack = p.master().id;
    engine.midiChannel = channel;
}

void Session::selectPattern(Id id) {
    if (id == pattern || project().findPattern(id) == nullptr)
        return;
    pattern = id;
    applyPlayback();
    notifySelection();
}

void Session::selectChannel(Id id) {
    if (id == channel || project().findChannel(id) == nullptr)
        return;
    channel = id;
    engine.midiChannel = id;
    notifySelection();
}

void Session::selectMixerTrack(Id id) {
    if (id == mixerTrack || project().findMixerTrack(id) == nullptr)
        return;
    mixerTrack = id;
    notifySelection();
}

// ---- Transport ------------------------------------------------------------------------------

void Session::applyPlayback() {
    playback.pattern = pattern;
    engine.setPlayback(playback);
}

void Session::setSongMode(bool on) {
    if (playback.songMode == on)
        return;
    playback.songMode = on;
    applyPlayback();
    engine.seek(0);
    notifySelection();
    notifyTransport();
}

void Session::setMetronome(bool on) {
    playback.metronome = on;
    applyPlayback();
    notifyTransport();
}

void Session::togglePlay() {
    if (isPlaying()) {
        engine.stop();
        finishRecording();
    } else {
        if (armed)
            startRecording();
        const bool counts = armed && prefs.values().getBoolValue("countIn", false);
        engine.play(counts ? project().beatsPerBar : 0);
    }
    notifyTransport();
}

void Session::stop() {
    if (! isPlaying())
        engine.panic();
    engine.stop();
    finishRecording();
    engine.seek(0);
    notifyTransport();
}

void Session::seek(int tick) {
    engine.seek(std::max(0, tick));
    notifyTransport();
}

void Session::previewSample(const juce::String& path) {
    pendingPreview = path;
    if (auto sample = library.get(path)) {
        pendingPreview.clear();
        playback.preview = std::move(sample);
        ++playback.previewSerial;
        applyPlayback();
    }
}

void Session::stopPreview() {
    pendingPreview.clear();
    playback.preview = nullptr;
    ++playback.previewSerial;
    applyPlayback();
}

void Session::changeListenerCallback(juce::ChangeBroadcaster*) {
    if (pendingPreview.isNotEmpty()) {
        if (library.state(pendingPreview) == SampleLibrary::State::missing) {
            post("Could not read " + juce::File::createFileWithoutCheckingPath(pendingPreview).getFileName(), true);
            pendingPreview.clear();
        } else {
            previewSample(pendingPreview);
        }
    }
    engine.refresh();
    listeners.call([](Listener& l) { l.samplesChanged(); });
}

// ---- Recording ------------------------------------------------------------------------------

juce::File Session::recordingFolder() const {
    return projectFile != juce::File() ? projectFile.getSiblingFile(projectFile.getFileNameWithoutExtension() + " samples")
                                       : juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("Sonarium Recordings");
}

void Session::setRecordArmed(bool on) {
    if (on && captureAudio)
        if (const auto error = host.enableInput(); error.isNotEmpty()) {
            post(error, true);
            on = false;
        }
    armed = on;
    if (! armed)
        finishRecording();
    notifyTransport();
}

void Session::startRecording() {
    if (! captureAudio)
        setSongMode(false); // notes go into the current pattern
    recordStartTick = (int) engine.position();
    RecordedNote stale;
    while (engine.nextRecordedNote(stale)) {}
    heldNotes.clear();
    if (! captureAudio) {
        recordingNotes = true;
        recordGesture = newGesture();
        return;
    }
    const auto target = recordingFolder().getChildFile("Recording " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S") + ".wav");
    if (const auto result = recorder.start(target, engine.sampleRate(), host.numInputs()); result.failed())
        post(result.getErrorMessage(), true);
}

void Session::finishRecording() {
    if (recordingNotes) {
        collectRecordedNotes();
        const auto end = engine.position();
        while (! heldNotes.empty()) // keys still down
            storeRecordedNote(heldNotes.begin()->second, end);
        recordingNotes = false;
    }
    if (! recorder.isRecording())
        return;
    const auto recorded = recorder.samplesWritten();
    recorder.stop();
    if (recorder.lostAudio())
        post("The disk was too slow, so parts of the recording are missing", true);
    if (recorded < (juce::int64) (engine.sampleRate() * 0.05)) {
        recorder.file().deleteFile();
        return;
    }
    store.beginTransaction("Record audio");
    const auto sample = run("sample.add", makeArgs({ { "path", recorder.file().getFullPathName() } })).id();
    if (sample == 0) {
        store.rollbackTransaction();
        return;
    }
    // Place the take on the first track that is free there.
    const auto& p = project();
    // The player heard the song late by the device and by slow plugins.
    const double latency = (host.roundTripLatency() + engine.latencyOf(p.master().id)) / engine.sampleRate();
    const int length = std::max(ticksPerStep, (int) ((recorded / engine.sampleRate() - latency) * p.bpm / 60.0 * ticksPerBeat));
    const auto isFree = [&](Id track) {
        return std::none_of(p.clips->begin(), p.clips->end(), [&](const Clip& c) {
            return c.track == track && c.start < recordStartTick + length && c.end() > recordStartTick;
        });
    };
    Id track = 0;
    for (const auto& t : p.tracks)
        if (track == 0 && isFree(t.id))
            track = t.id;
    if (track == 0)
        track = run("track.add", makeArgs({ { "name", "Recordings" } })).id();
    run("clips.add", makeArgs({ { "clips", juce::Array<juce::var> { makeArgs({ { "kind", "audio" }, { "source", sample }, { "track", track },
        { "start", recordStartTick }, { "length", length }, { "audioOffset", latency } }) } } }));
    store.commitTransaction();
    post("Recorded " + recorder.file().getFileName());
}

void Session::collectRecordedNotes() {
    RecordedNote event;
    while (engine.nextRecordedNote(event)) {
        if (! recordingNotes)
            continue;
        const auto target = event.note.channel;
        const auto key = std::make_pair(target, event.note.key);
        if (event.note.on)
            heldNotes[key] = event;
        else if (const auto held = heldNotes.find(key); held != heldNotes.end())
            storeRecordedNote(held->second, event.tick);
    }
}

void Session::storeRecordedNote(RecordedNote started, double endTick) {
    heldNotes.erase({ started.note.channel, started.note.key });
    const auto* p = project().findPattern(pattern);
    const int start = juce::roundToInt(started.tick);
    int length = juce::roundToInt(endTick) - start;
    if (length <= 0) // released after the pattern looped
        length += p->lengthInTicks(project().beatsPerBar);
    run("notes.add", makeArgs({ { "pattern", pattern }, { "channel", started.note.channel }, { "notes", juce::Array<juce::var> {
        makeArgs({ { "start", start }, { "length", std::max(ticksPerStep / 4, length) }, { "key", started.note.key },
                   { "velocity", started.note.velocity } }) } } }), recordGesture);
}

void Session::timerCallback() {
    engine.collectGarbage();
    collectRecordedNotes();
    if (juce::Time::getMillisecondCounter() - lastPluginCheck > 250) {
        lastPluginCheck = juce::Time::getMillisecondCounter();
        storePluginStates(false);
        if (const int latency = pluginHost.totalLatency(); latency != pluginLatency) {
            pluginLatency = latency;
            engine.refresh();
        }
    }
    if (armed && isPlaying() && host.takeMidiActivity())
        lastAutosave = juce::Time::getMillisecondCounter(); // never write files in the middle of a take
    if (juce::Time::getMillisecondCounter() - lastAutosave > (juce::uint32) prefs.autosaveMinutes() * 60000u)
        autosave();
}

// ---- Files ----------------------------------------------------------------------------------

juce::String Session::displayName() const {
    return projectFile != juce::File() ? projectFile.getFileNameWithoutExtension() : project().title.isNotEmpty() ? project().title : juce::String("Untitled");
}

void Session::replaceProject(Project replacement, const juce::File& file) {
    engine.stop();
    finishRecording();
    engine.seek(0);
    projectFile = file;
    pattern = channel = mixerTrack = 0;
    recovery.clear();
    library.refresh();
    pluginHost.unloadAll();
    engine.forgetProcessors(); // ids start again in every project
    store.reset(std::move(replacement));
    playback.songMode = ! project().clips->empty();
    applyPlayback();
    notifySelection();
    notifyTransport();
}

void Session::newProject(bool empty) { replaceProject(empty ? createEmptyProject() : createDefaultProject(), {}); }

juce::Result Session::open(const juce::File& file) {
    Project loaded;
    if (const auto result = ProjectFile::load(file, loaded, prefs.sampleFolders()); result.failed())
        return result;
    replaceProject(std::move(loaded), file);
    prefs.addRecentFile(file);
    if (const auto missing = ProjectFile::missingSamples(project()).size(); missing > 0)
        post(juce::String((int) missing) + (missing == 1 ? " sample is" : " samples are") + " missing. Right-click its channel to locate it", true);
    if (const auto plugins = pluginHost.missing(project()); ! plugins.isEmpty())
        post("Not installed: " + plugins.joinIntoString(", ") + ". Scan for plugins in the settings", true);
    return juce::Result::ok();
}

juce::Result Session::openDemo() {
    replaceProject(createEmptyProject(), {});
    const auto outcome = CommandScript::run(store, juce::JSON::parse(FactoryContent::textAsset("demo-song.json")), "Demo song");
    if (outcome.status.failed())
        return outcome.status;
    replaceProject(project(), {});
    const auto channelsUsed = [](const Pattern& p) { return p.notes.size(); };
    const auto& patterns = project().patterns; // start with the drums, which show the channel rack best
    if (const auto busiest = std::max_element(patterns.begin(), patterns.end(), [&](const auto& a, const auto& b) { return channelsUsed(a) < channelsUsed(b); }); busiest != patterns.end())
        selectPattern(busiest->id);
    return juce::Result::ok();
}

juce::Result Session::save(const juce::File& file, bool withSamples) {
    storePluginStates();
    if (withSamples) {
        auto copy = project();
        if (const auto result = ProjectFile::saveWithSamples(copy, file); result.failed())
            return result;
        store.apply("Collect samples", {}, [&](Project& p) { p.samples = copy.samples; return juce::Result::ok(); });
    } else if (const auto result = ProjectFile::save(project(), file); result.failed()) {
        return result;
    }
    projectFile = file;
    store.markSaved();
    recovery.clear();
    prefs.addRecentFile(file);
    notifyTransport(); // the title shows the name
    return juce::Result::ok();
}

void Session::restore(Recovery::Found found) {
    replaceProject(std::move(found.project), found.originalFile);
    store.markModified();
    autosavedRevision = -1;
    autosave(); // the work is now covered by this instance
    found.recoveryFile.deleteFile();
    notifyTransport();
}

void Session::autosave() {
    lastAutosave = juce::Time::getMillisecondCounter();
    if (! store.isModified() || store.inTransaction() || autosavedRevision == store.currentRevision())
        return;
    recovery.store(project(), projectFile);
    autosavedRevision = store.currentRevision();
}

// ---- Import ---------------------------------------------------------------------------------

Id Session::addSampleChannel(const juce::String& path) {
    const auto id = run("channel.add", makeArgs({ { "instrument", "sampler" }, { "sample", path } })).id();
    if (id != 0)
        selectChannel(id);
    return id;
}

void Session::sliceToPattern(Id id) {
    store.beginTransaction("Slice loop");
    addSliceNotes(id);
    store.commitTransaction();
}

void Session::addSliceNotes(Id id) {
    const auto* c = project().findChannel(id);
    const auto* sample = c != nullptr && c->instrument.type == "slicer" ? project().findSample(c->sample) : nullptr;
    const auto data = sample != nullptr ? library.getNow(sample->path) : nullptr;
    if (data == nullptr) {
        post("Choose a sound for the slicer first", true);
        return;
    }
    const auto slices = slicesFor(*data, c->instrument.params);
    const double beats = std::max(1.0, std::round(data->seconds() * guessTempo(data->seconds(), sample->name) / 60.0));
    const int length = (int) std::min(256.0, beats) * ticksPerBeat;
    juce::Array<juce::var> notes;
    for (int i = 0; i < slices.count; ++i) {
        const auto tick = [&](int slice) { return (int) std::lround((double) slices.starts[(size_t) slice] / data->length() * length); };
        notes.add(makeArgs({ { "start", tick(i) }, { "length", std::max(1, tick(i + 1) - tick(i)) }, { "key", firstSliceKey + i }, { "velocity", 0.8f } }));
    }
    std::vector<Id> old;
    for (const auto& n : project().findPattern(pattern)->notesFor(id))
        old.push_back(n.id);
    if (! old.empty())
        run("notes.remove", makeArgs({ { "pattern", pattern }, { "channel", id }, { "ids", makeIdList(old) } }));
    if (project().findPattern(pattern)->steps * ticksPerStep < length)
        run("pattern.set", makeArgs({ { "pattern", pattern }, { "steps", length / ticksPerStep } }));
    run("notes.add", makeArgs({ { "pattern", pattern }, { "channel", id }, { "notes", notes } }));
    selectChannel(id);
    post("Cut into " + juce::String(slices.count) + " slices");
}

void Session::sliceFile(const juce::String& path) {
    const auto name = path.replaceCharacter('\\', '/').fromLastOccurrenceOf("/", false, false).upToLastOccurrenceOf(".", false, false);
    store.beginTransaction("Slice loop");
    const auto target = run("pattern.add", makeArgs({ { "name", name } })).id();
    const auto id = run("channel.add", makeArgs({ { "instrument", "slicer" }, { "sample", path } })).id();
    if (target == 0 || id == 0) {
        store.rollbackTransaction();
        return;
    }
    selectPattern(target);
    addSliceNotes(id);
    store.commitTransaction();
}

juce::Result Session::importMidi(const juce::File& file) {
    MidiFiles::Content content;
    if (const auto result = MidiFiles::read(file, content); result.failed())
        return result;
    store.beginTransaction("Import MIDI");
    int end = ticksPerStep;
    for (const auto& t : content.tracks)
        for (const auto& n : t.notes)
            end = std::max(end, n.end());
    const int bar = project().ticksPerBar();
    const int steps = std::min(1024, (end + bar - 1) / bar * bar / ticksPerStep);
    const auto target = run("pattern.add", makeArgs({ { "name", file.getFileNameWithoutExtension() }, { "steps", steps } })).id();
    if (content.bpm >= 20.0 && content.bpm <= 400.0)
        run("project.set", makeArgs({ { "bpm", content.bpm } }));
    bool complete = true;
    for (const auto& t : content.tracks) {
        const auto c = run("channel.add", makeArgs({ { "instrument", "synth" }, { "name", t.name } })).id();
        juce::Array<juce::var> notes;
        for (const auto& n : t.notes)
            if (n.end() <= 1024 * ticksPerStep)
                notes.add(makeArgs({ { "start", n.start }, { "length", n.length }, { "key", n.key }, { "velocity", n.velocity } }));
            else
                complete = false;
        run("notes.add", makeArgs({ { "pattern", target }, { "channel", c }, { "notes", notes } }));
    }
    store.commitTransaction();
    selectPattern(target);
    post(complete ? "Imported " + file.getFileName() : "Imported the first 64 bars of " + file.getFileName(), ! complete);
    return juce::Result::ok();
}

} // namespace sonarium
