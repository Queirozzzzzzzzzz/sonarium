#include "app/Session.h"

#include "audio/AudioExport.h"
#include "audio/Slices.h"
#include "project/FactoryContent.h"
#include "project/MidiFiles.h"
#include "project/ProjectFile.h"

namespace sonarium {

Session::Session()
    : engine([this](const juce::String& path, const SampleVariant& variant) { return library.get(path, variant); }, &pluginHost),
      host(engine, recorder, prefs), recovery(appDataFolder().getChildFile("Recovery")) {
    FactoryContent::unpack();
    store.addListener(this);
    library.addChangeListener(this);
    host.onNotice = [this](const juce::String& text, bool isError) { post(text, isError); };
    host.beforeRestart = [this] {
        if (recorder.isRecording())
            finishRecording(); // its file has the rate of the device that is gone
    };
    replaceProject(createDefaultProject(), {});
    startTimerHz(30);
}

Session::~Session() {
    stopTimer();
    cancelClipRender();
    host.close();
    recorder.stop();
    library.removeChangeListener(this);
    store.removeListener(this);
    recovery.clear();
}

// ---- Editing --------------------------------------------------------------------------------

CommandResult Session::run(const juce::String& name, const juce::var& args, const juce::String& mergeKey) {
    if (name.endsWith(".duplicate"))
        storePluginStates(); // the copy starts with what the plugin has now
    auto result = dispatcher.run(name, args, mergeKey);
    if (! result.ok())
        post(result.error(), true);
    return result;
}

CommandScript::Outcome Session::runScript(const juce::var& script, const juce::String& undoLabel, const juce::File& folder) {
    storePluginStates();
    return CommandScript::run(store, script, undoLabel, [this](const auto& name, const auto& args) { return run(name, args); }, folder);
}

CommandResult Session::setControl(Id target, const juce::String& param, float value, const juce::String& mergeKey) {
    const auto with = [](const juce::String& name, const juce::var& v, juce::var args = makeArgs({})) {
        args.getDynamicObject()->setProperty(name, v);
        return args;
    };
    if (target == 0)
        return run("project.set", with(param, value), mergeKey);
    if (project().findChannel(target) != nullptr)
        return run("channel.set", with(param, value, makeArgs({ { "channel", target } })), mergeKey);
    if (const auto* send = project().findSend(target, param))
        return run("mixer.send", makeArgs({ { "track", target }, { "target", send->target }, { "amount", value } }), mergeKey);
    if (project().findMixerTrack(target) != nullptr)
        return run("mixer.set", with(param, value, makeArgs({ { "track", target } })), mergeKey);
    return run("device.set", makeArgs({ { "device", target }, { "params", with(param, value) } }), mergeKey);
}

void Session::learnController(Id target, const juce::String& param) {
    const std::pair wanted { target, param };
    if (learning == wanted) {
        learning.reset();
        post("No MIDI controller was linked");
        return;
    }
    AudioHost::Controller stale;
    while (host.nextController(stale)) {}
    learning = wanted;
    post("Now move a knob or fader on your MIDI device to link it to " + project().describeTarget(target, param));
}

void Session::followControllers() {
    std::map<std::pair<int, int>, int> moved; // only the last position counts
    AudioHost::Controller event;
    while (host.nextController(event))
        moved[{ event.channel, event.number }] = event.value;
    if (moved.empty())
        return;
    if (learning) {
        const auto [target, param] = *std::exchange(learning, std::nullopt);
        const auto [channel_, number] = moved.begin()->first;
        if (run("controller.link", makeArgs({ { "channel", channel_ }, { "controller", number }, { "target", target }, { "param", param } })).ok())
            post("Linked controller " + juce::String(number) + " to " + project().describeTarget(target, param));
        return;
    }
    const auto now = juce::Time::getMillisecondCounter();
    if (now - lastController > 1000)
        controllerGesture = newGesture(); // a pause ends the undo step
    lastController = now;
    const auto links = project().controllers; // a copy, as each command replaces the project
    for (const auto& link : links)
        if (const auto found = moved.find({ link.channel, link.controller }); found != moved.end()) {
            const float position = (float) found->second / 127.0f;
            if (link.param.startsWith(pluginParamPrefix)) {
                if (const auto plugin = pluginHost.find(link.target))
                    if (const int index = plugin->parameterIndex(link.param.substring(pluginParamPrefix.length())); index >= 0)
                        plugin->processor().getParameters()[index]->setValueNotifyingHost(position);
            } else if (const auto* spec = project().findParam(link.target, link.param)) {
                setControl(link.target, link.param, spec->denormalise(position), controllerGesture);
            }
        }
}

void Session::recordPitchWheel() {
    const float bend = engine.midiBend;
    const bool other = channel != wheelChannel;
    if (recordingControls && isPlaying() && (bend != wheelBend || (other && bend != 0.0f))) {
        bool isNew = false;
        const auto move = [&](Id id, float from, float to) {
            if (const auto* c = project().findChannel(id))
                isNew |= controls.move(id, pitchSpec(), pitchSpec().id, c->pitch + from, c->pitch + to, (int) engine.position())
                         && playback.manual.insert({ id, pitchSpec().id }).second;
        };
        if (other)
            move(wheelChannel, wheelBend, 0.0f);
        move(channel, other ? 0.0f : wheelBend, bend);
        if (isNew)
            engine.setPlayback(playback);
    }
    wheelBend = bend;
    wheelChannel = channel;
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

void Session::undo(int steps) {
    storePluginStates();
    const auto label = store.undoLabel();
    int done = 0;
    while (done < steps && store.undo())
        ++done;
    if (done > 0)
        post(done == 1 ? "Undid: " + label : "Undid " + juce::String(done) + " steps");
}

void Session::redo(int steps) {
    storePluginStates();
    const auto label = store.redoLabel();
    int done = 0;
    while (done < steps && store.redo())
        ++done;
    if (done > 0)
        post(done == 1 ? "Redid: " + label : "Redid " + juce::String(done) + " steps");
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
    bool playbackChanged = oldPattern != pattern;
    if (recordingControls && isPlaying())
        for (const auto& moved : controls.follow(before, now, (int) engine.position()))
            playbackChanged |= playback.manual.insert(moved).second; // from now on the hand leads, not an older curve
    if (playbackChanged)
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
        silence();
    engine.stop();
    finishRecording();
    engine.seek(0);
    notifyTransport();
}

void Session::silence() {
    host.releaseKeys();
    engine.panic();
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
        library.releaseUnused(256 << 20);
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
    if (on && source == RecordSource::audio)
        if (const auto error = host.enableInput(); error.isNotEmpty()) {
            post(error, true);
            on = false;
        }
    armed = on;
    if (! armed)
        finishRecording();
    notifyTransport();
}

void Session::setRecordSource(RecordSource wanted) {
    if (wanted == source)
        return;
    const bool wasArmed = armed;
    if (armed)
        setRecordArmed(false); // ends a take
    source = wanted;
    if (wasArmed)
        setRecordArmed(true); // may have to open an input
    notifyTransport();
}

void Session::startRecording() {
    setSongMode(source == RecordSource::notes ? false : source == RecordSource::controls ? true : songMode()); // notes go into the current pattern
    if (source == RecordSource::controls) {
        recordingControls = true;
        wheelChannel = channel;
        wheelBend = 0.0f; // so that a wheel that is already held counts as a movement
        return;
    }
    recordStartTick = (int) engine.position();
    RecordedNote stale;
    while (engine.nextRecordedNote(stale)) {}
    heldNotes.clear();
    if (source == RecordSource::notes) {
        recordingNotes = true;
        recordGesture = newGesture();
        return;
    }
    const auto target = recordingFolder().getChildFile("Recording " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S") + ".wav");
    recordLatency = host.roundTripLatency();
    if (const auto result = recorder.start(target, engine.sampleRate(), host.numInputs()); result.failed())
        post(result.getErrorMessage(), true);
}

void Session::clearAutomation(Id target, const juce::String& param, int start, int end) {
    const auto& now = project();
    std::vector<Clip> older;
    for (const auto& c : *now.clips) {
        const auto* curve = c.kind == ClipKind::automation && ! c.mute && c.start < end && c.end() > start ? now.findAutomation(c.source) : nullptr;
        const auto* track = now.findTrack(c.track);
        if (curve != nullptr && curve->target == target && curve->param == param && track != nullptr && ! track->mute)
            older.push_back(c);
    }
    for (const auto& c : older) {
        const auto split = [this](Id clip, int at) { return run("clip.split", makeArgs({ { "clip", clip }, { "at", at } })).id(); };
        const Id covered = c.start < start ? split(c.id, start) : c.id;
        if (c.end() > end)
            split(covered, end);
        run("clips.remove", makeArgs({ { "ids", juce::Array<juce::var> { covered } } }));
    }
}

void Session::finishControls() {
    recordingControls = false;
    if (const auto* bent = wheelBend != 0.0f ? project().findChannel(wheelChannel) : nullptr) // do not leave the rest of the song out of tune
        controls.move(wheelChannel, pitchSpec(), pitchSpec().id, bent->pitch + wheelBend, bent->pitch, (int) engine.position());
    wheelBend = 0.0f;
    const auto takes = controls.finish();
    playback.manual.clear();
    applyPlayback();
    if (takes.empty())
        return;
    store.beginTransaction("Record automation");
    int added = 0;
    for (const auto& take : takes) {
        const auto* spec = project().findParam(take.target, take.param);
        if (spec == nullptr) // deleted during the take
            continue;
        juce::Array<juce::var> points;
        for (const auto& p : take.points)
            points.add(makeArgs({ { "tick", p.tick }, { "value", p.value } }));
        const auto curve = run("automation.add", makeArgs({ { "target", take.target }, { "param", take.param }, { "points", points } }));
        if (! curve.ok())
            continue;
        const int length = (take.points.back().tick / ticksPerBeat + 1) * ticksPerBeat; // afterwards the last value stays
        clearAutomation(take.target, take.param, take.start, take.start + length);
        run("clips.add", makeArgs({ { "clips", juce::Array<juce::var> { makeArgs({ { "kind", "automation" }, { "source", curve.id() },
            { "track", freeTrack(take.start, length, "Automation") }, { "start", take.start }, { "length", length } }) } } }));
        setControl(take.target, take.param, take.original); // what applies before the first clip
        ++added;
    }
    store.commitTransaction();
    post(added == 1 ? "Recorded an automation clip" : "Recorded " + juce::String(added) + " automation clips");
}

void Session::finishRecording() {
    if (recordingControls)
        finishControls();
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
    const double latency = (recordLatency + engine.latencyOf(p.master().id)) / engine.sampleRate();
    const int length = std::max(ticksPerStep, (int) ((recorded / engine.sampleRate() - latency) * p.bpm / 60.0 * ticksPerBeat));
    const auto track = freeTrack(recordStartTick, length, "Recordings");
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
    finishClipRender();
    updateVocals();
    engine.collectGarbage();
    collectRecordedNotes();
    followControllers();
    recordPitchWheel();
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

// ---- Clips to audio -------------------------------------------------------------------------

struct Session::ClipRender {
    ClipRender(const Project& p, const ExportOptions& o, const juce::File& target, SampleLibrary& library, PluginProvider& provider, std::vector<Id> list)
        : work(p, o, target, library, &provider), clips(std::move(list)), options(o) {
        thread.addJob([this] {
            result = work.run([this](float) { return ! cancelled; });
            done = true;
        });
    }
    AudioExport work;
    std::vector<Id> clips;
    ExportOptions options;
    juce::Result result = juce::Result::ok();
    std::atomic<bool> cancelled { false }, done { false };
    juce::ThreadPool thread { juce::ThreadPoolOptions {}.withThreadName("Render clips").withNumberOfThreads(1) }; // last, so it ends first
};

Id Session::freeTrack(int start, int length, const juce::String& nameIfNew, Id output) {
    for (const auto& t : project().tracks)
        if ((output == 0 || t.mixerTrack == output) && std::none_of(project().clips->begin(), project().clips->end(), [&](const Clip& c) { return c.track == t.id && c.start < start + length && c.end() > start; }))
            return t.id;
    return run("track.add", nameIfNew.isNotEmpty() ? makeArgs({ { "name", nameIfNew } }) : makeArgs({})).id();
}

void Session::renderClips(const std::vector<Id>& ids) {
    if (clipRender != nullptr) {
        post("Clips are being rendered already", true);
        return;
    }
    storePluginStates();
    auto copy = project();
    const auto master = copy.master().id;
    ExportOptions options;
    options.format = ExportOptions::Format::wav32;
    options.render.sampleRate = engine.sampleRate();
    options.render.startTick = std::numeric_limits<int>::max();
    std::vector<Id> chosen;
    juce::String name;
    std::erase_if(copy.clips.edit(), [&](const Clip& c) {
        if (c.kind == ClipKind::automation)
            return copy.findAutomation(c.source)->target == master; // like the master's effects, applied when the result plays
        if (c.mute || std::find(ids.begin(), ids.end(), c.id) == ids.end())
            return true;
        if (chosen.empty())
            name = c.kind == ClipKind::pattern ? copy.findPattern(c.source)->name : copy.findSample(c.source)->name;
        chosen.push_back(c.id);
        options.render.startTick = std::min(options.render.startTick, c.start);
        options.render.endTick = std::max(options.render.endTick, c.end());
        return false;
    });
    if (chosen.empty()) {
        post("Select pattern or audio clips that are not muted", true);
        return;
    }
    copy.mixer.front().effects.clear();
    copy.mixer.front().volume = 1.0f;
    copy.mixer.front().pan = 0.0f;
    copy.mixer.front().mute = false;
    const auto file = recordingFolder().getChildFile(juce::File::createLegalFileName(name) + " " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S") + ".wav").getNonexistentSibling();
    clipRender = std::make_unique<ClipRender>(copy, options, file, library, pluginHost.offline(), chosen);
    post("Rendering " + name + "...");
}

void Session::cancelClipRender() {
    if (clipRender != nullptr)
        clipRender->cancelled = true;
    clipRender.reset(); // waits for the thread
}

void Session::finishClipRender() {
    if (clipRender == nullptr || ! clipRender->done)
        return;
    const auto finished = std::move(clipRender);
    if (finished->result.failed()) {
        post(finished->result.getErrorMessage(), true);
        return;
    }
    const auto file = finished->work.files().front();
    const auto audio = library.getNow(file.getFullPathName());
    if (audio == nullptr || audio->audio.getMagnitude(0, audio->length()) < 1.0e-5f) {
        file.deleteFile();
        post("These clips make no sound, so there is nothing to keep", true);
        return;
    }
    const int start = finished->options.render.startTick;
    const int length = std::max(finished->options.render.endTick - start, (int) std::ceil(audio->seconds() * project().bpm / 60.0 * ticksPerBeat)); // with the tail
    store.beginTransaction("Render to audio clip");
    juce::Array<juce::var> muted;
    for (const auto id : finished->clips)
        if (project().findClip(id) != nullptr) // it may have been deleted meanwhile
            muted.add(makeArgs({ { "id", id }, { "mute", true } }));
    const auto sample = run("sample.add", makeArgs({ { "path", file.getFullPathName() } })).id();
    const auto track = freeTrack(start, length, {}, project().master().id); // the sound went through its mixer tracks already
    const bool placed = run("clips.add", makeArgs({ { "clips", juce::Array<juce::var> { makeArgs({ { "kind", "audio" }, { "source", sample }, { "track", track }, { "start", start }, { "length", length } }) } } })).ok();
    if (! placed || (! muted.isEmpty() && ! run("clips.set", makeArgs({ { "clips", muted } })).ok())) {
        store.rollbackTransaction();
        return;
    }
    store.commitTransaction();
    post("Rendered to " + file.getFileName() + ". The original clips are muted");
}

// ---- Vocals ---------------------------------------------------------------------------------

void Session::renderVocals(const std::vector<Id>& phrases) {
    if (vocals != nullptr) {
        post("Vocals are being rendered already", true);
        return;
    }
    if (phrases.empty()) {
        post("All phrases have been rendered. Change one, or give it another seed");
        return;
    }
    vocals = std::make_unique<VocalJob>(project(), phrases, prefs.vocalSettings(), recordingFolder());
    listeners.call([](Listener& l) { l.vocalsChanged(); });
}

void Session::cancelVocals() {
    if (vocals == nullptr)
        return;
    vocals->cancel(); // what is finished stays, and the timer takes the rest from here
    post("Cancelled. Finished phrases are kept");
}

void Session::updateVocals() {
    if (vocals == nullptr || store.inTransaction())
        return;
    const auto status = vocals->status(); // before update(), so that nothing is left behind
    const auto placed = vocals->update(project(), [this](const auto& name, const auto& args, const auto& key) { return run(name, args, key); });
    if (! status.finished && placed.wasOk())
        return;
    vocals.reset();
    if (placed.failed())
        post(placed.getErrorMessage(), true);
    else if (status.result.failed() && status.text != "Cancelled")
        post(status.text, true);
    else if (status.result.wasOk())
        post("Vocals are ready");
    listeners.call([](Listener& l) { l.vocalsChanged(); });
}

// ---- Files ----------------------------------------------------------------------------------

juce::String Session::displayName() const {
    return projectFile != juce::File() ? projectFile.getFileNameWithoutExtension() : project().title.isNotEmpty() ? project().title : juce::String("Untitled");
}

void Session::replaceProject(Project replacement, const juce::File& file) {
    cancelClipRender();
    vocals.reset();
    engine.stop();
    finishRecording();
    engine.seek(0);
    listeners.call([](Listener& l) { l.projectClosing(); });
    projectFile = file;
    pattern = channel = mixerTrack = 0;
    recovery.clear();
    library.refresh();
    pluginHost.unloadAll();
    engine.forgetProcessors(); // ids start again in every project
    store.reset(std::move(replacement));
    learning.reset();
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
    reportMissing();
    return juce::Result::ok();
}

void Session::reportMissing() {
    if (const auto missing = ProjectFile::missingSamples(project()).size(); missing > 0)
        post(juce::String((int) missing) + (missing == 1 ? " sample is" : " samples are") + " missing. Right-click its channel to locate it", true);
    if (const auto plugins = pluginHost.missing(project()); ! plugins.isEmpty())
        post("Not installed: " + plugins.joinIntoString(", ") + ". Scan for plugins in the settings", true);
}

juce::Result Session::openDemo() { return newFromTemplate({ {}, "demo-song.json", {} }); }

juce::Result Session::newFromTemplate(const Templates::Template& chosen) {
    Project loaded;
    if (const auto result = Templates::load(chosen, loaded, prefs.sampleFolders()); result.failed())
        return result;
    replaceProject(std::move(loaded), {});
    const auto channelsUsed = [](const Pattern& p) { return p.notes.size(); };
    const auto& patterns = project().patterns; // start with the drums, which show the channel rack best
    if (const auto busiest = std::max_element(patterns.begin(), patterns.end(), [&](const auto& a, const auto& b) { return channelsUsed(a) < channelsUsed(b); }); busiest != patterns.end())
        selectPattern(busiest->id);
    reportMissing();
    return juce::Result::ok();
}

juce::Result Session::saveTemplate(const juce::String& name) {
    storePluginStates();
    return Templates::save(project(), name);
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
    int end = ticksPerStep;
    for (const auto& t : content.tracks)
        for (const auto& n : t.notes)
            end = std::max(end, n.end());
    // One pattern, or several in a row for what is longer than a pattern can be
    const int bar = project().ticksPerBar(), longest = 1024 * ticksPerStep / bar * bar;
    const auto name = file.getFileNameWithoutExtension();
    store.beginTransaction("Import MIDI");
    if (content.bpm >= 20.0 && content.bpm <= 400.0)
        run("project.set", makeArgs({ { "bpm", content.bpm } }));
    std::vector<Id> channels;
    for (const auto& t : content.tracks)
        channels.push_back(run("channel.add", makeArgs({ { "instrument", "synth" }, { "name", t.name } })).id());
    bool complete = content.complete;
    Id first = 0;
    juce::Array<juce::var> clips;
    const int songEnd = project().songLength();
    for (int from = 0, part = 1; from < end; from += longest, ++part) {
        Id target = 0;
        for (size_t i = 0; i < content.tracks.size(); ++i) {
            juce::Array<juce::var> notes;
            for (const auto& n : content.tracks[i].notes)
                if (n.start >= from && n.start < from + longest)
                    notes.add(makeArgs({ { "start", n.start - from }, { "length", std::min(n.length, from + longest - n.start) }, { "key", n.key }, { "velocity", n.velocity } }));
            if (notes.isEmpty())
                continue;
            if (target == 0) {
                const int length = std::min(longest, (end - from + bar - 1) / bar * bar);
                target = run("pattern.add", makeArgs({ { "name", end > longest ? name + " " + juce::String(part) : name }, { "steps", length / ticksPerStep } })).id();
                clips.add(makeArgs({ { "kind", "pattern" }, { "source", target }, { "start", songEnd + from }, { "length", length } }));
            }
            complete &= run("notes.add", makeArgs({ { "pattern", target }, { "channel", channels[i] }, { "notes", notes } })).ok();
        }
        first = first != 0 ? first : target;
    }
    if (clips.size() > 1) {
        const auto track = freeTrack(songEnd, end, name);
        for (auto& c : clips)
            c.getDynamicObject()->setProperty("track", track);
        run("clips.add", makeArgs({ { "clips", clips } }));
    }
    store.commitTransaction();
    selectPattern(first);
    if (clips.size() > 1)
        setSongMode(true);
    const auto what = file.getFileName() + (clips.size() > 1 ? " as " + juce::String(clips.size()) + " patterns in the playlist" : juce::String());
    post(complete ? "Imported " + what : "Imported " + what + ". Some notes were damaged and are missing", ! complete);
    return juce::Result::ok();
}

} // namespace sonarium
