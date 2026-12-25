#include "TestSupport.h"

#include "app/Session.h"
#include "project/ProjectSerializer.h"
#include "audio/OfflineRenderer.h"
#include "audio/Slices.h"
#include "core/Scales.h"
#include "project/FactoryContent.h"
#include "project/MidiFiles.h"
#include "project/Presets.h"

using namespace sonarium;

struct SessionTests : juce::UnitTest {
    SessionTests() : UnitTest("Session", "Session") {}

    /** Runs the engine as an audio device would. */
    static void process(Engine& engine, int blocks) {
        juce::AudioBuffer<float> out(2, 512);
        float* channels[] = { out.getWritePointer(0), out.getWritePointer(1) };
        for (int i = 0; i < blocks; ++i)
            engine.process(channels, 2, 512);
    }

    // On its own, as objects that hold an engine are too large to share the stack with those below.
    /** Audio devices that exist only in this test, so that they can be unplugged. */
    struct FakeDevices : juce::AudioIODeviceType {
        struct Device : juce::AudioIODevice {
            Device(const juce::String& n, const juce::String& kind, double r, bool hasInput) : AudioIODevice(n, kind), rate(r), input(hasInput) {}
            juce::StringArray getOutputChannelNames() override { return { "L", "R" }; }
            juce::StringArray getInputChannelNames() override { return input ? juce::StringArray { "L", "R" } : juce::StringArray(); }
            juce::Array<double> getAvailableSampleRates() override { return { rate }; }
            juce::Array<int> getAvailableBufferSizes() override { return { 256 }; }
            int getDefaultBufferSize() override { return 256; }
            juce::String open(const juce::BigInteger&, const juce::BigInteger&, double, int) override { opened = true; return {}; }
            void close() override { stop(); opened = false; }
            bool isOpen() override { return opened; }
            void start(juce::AudioIODeviceCallback* c) override { callback = c; if (c != nullptr) c->audioDeviceAboutToStart(this); }
            void stop() override { if (auto* c = std::exchange(callback, nullptr)) c->audioDeviceStopped(); }
            bool isPlaying() override { return callback != nullptr; }
            juce::String getLastError() override { return {}; }
            int getCurrentBufferSizeSamples() override { return 256; }
            double getCurrentSampleRate() override { return rate; }
            int getCurrentBitDepth() override { return 32; }
            juce::BigInteger getActiveOutputChannels() const override { return 3; }
            juce::BigInteger getActiveInputChannels() const override { return input ? 3 : 0; }
            int getOutputLatencyInSamples() override { return 0; }
            int getInputLatencyInSamples() override { return 0; }
            void run(int blocks) {
                juce::AudioBuffer<float> in(2, 256), out(2, 256);
                in.clear();
                for (int i = 0; i < blocks && callback != nullptr; ++i)
                    callback->audioDeviceIOCallbackWithContext(in.getArrayOfReadPointers(), input ? 2 : 0, out.getArrayOfWritePointers(), 2, 256, {});
            }
            double rate;
            bool input, opened = false;
            juce::AudioIODeviceCallback* callback = nullptr;
        };
        explicit FakeDevices(const juce::String& name = "Fake") : AudioIODeviceType(name) {}
        void scanForDevices() override {}
        juce::StringArray getDeviceNames(bool) const override { return names; }
        int getDefaultDeviceIndex(bool) const override { return 0; }
        int getIndexOfDevice(juce::AudioIODevice* d, bool) const override { return d != nullptr ? names.indexOf(d->getName()) : -1; }
        bool hasSeparateInputsAndOutputs() const override { return false; }
        juce::AudioIODevice* createDevice(const juce::String& out, const juce::String& in) override {
            const auto name = out.isNotEmpty() ? out : in;
            return names.contains(name) && ! broken ? new Device(name, getTypeName(), name == "Interface" ? 44100.0 : 48000.0, in.isNotEmpty()) : nullptr;
        }
        void plug(const juce::StringArray& now) {
            names = now;
            callDeviceChangeListeners();
            test::runMessages(50);
        }
        juce::StringArray names;
        bool broken = false;
    };

    static juce::Array<juce::var> idsOf(const Session& s, ClipKind kind) {
        juce::Array<juce::var> ids;
        for (const auto& c : *s.project().clips)
            if (c.kind == kind)
                ids.add(c.id);
        return ids;
    }

    void testDevicesComeAndGo() {
        beginTest("Audio devices come and go");
        {
            Session s;
            auto& devices = s.audio().devices();
            auto* fake = new FakeDevices;
            devices.addAudioDeviceType(std::unique_ptr<juce::AudioIODeviceType>(fake)); // the only one, so no real device is touched
            const auto output = [&] { return devices.getCurrentAudioDevice() != nullptr ? devices.getCurrentAudioDevice()->getName() : juce::String(); };
            s.audio().open(nullptr);
            expect(output().isEmpty() && ! s.audio().isRunning(), "started without any device");
            fake->plug({ "Speakers" });
            expectEquals(output(), juce::String("Speakers"));
            expect(s.audio().isRunning());
            fake->plug({ "Speakers", "Interface" });
            expectEquals(output(), juce::String("Speakers"), "a new device is not used unasked");
            auto setup = devices.getAudioDeviceSetup();
            setup.outputDeviceName = setup.inputDeviceName = "Interface";
            expect(devices.setAudioDeviceSetup(setup, true).isEmpty());
            test::runMessages(50);
            expect(output() == "Interface" && s.audio().numInputs() == 2);
            expectEquals(s.audioEngine().sampleRate(), 44100.0);

            // Unplugged in the middle of a take: the take ends, playing goes on
            const auto samples = s.project().samples.size();
            const test::TemporaryFolder folder;
            expect(s.save(folder.file("Take.sonarium")).wasOk());
            s.setSongMode(true);
            s.setRecordSource(Session::RecordSource::audio);
            s.setRecordArmed(true);
            s.togglePlay();
            expect(s.isRecording());
            static_cast<FakeDevices::Device*>(devices.getCurrentAudioDevice())->run(172); // one second
            fake->plug({ "Speakers" });
            expectEquals(output(), juce::String("Speakers"));
            expectEquals(s.audioEngine().sampleRate(), 48000.0);
            expect(! s.isRecording() && s.isPlaying());
            expectEquals(s.project().samples.size(), samples + 1, "the take was kept");
            const auto clip = s.project().clips->empty() ? Clip() : s.project().clips->back();
            expectWithinAbsoluteError((double) clip.length / s.project().ticksPerBar(), s.project().bpm / 60.0 / s.project().beatsPerBar, 0.02, "one second long");
            s.stop();
            fake->plug({ "Speakers", "Interface" });
            expectEquals(output(), juce::String("Interface"), "the chosen device is used again when it is back");
            fake->plug({});
            expect(output().isEmpty() && ! s.audio().isRunning());
            fake->plug({ "Interface" });
            expectEquals(output(), juce::String("Interface"));

            // Another kind of driver whose device does not open: stay there, so that another can be chosen
            auto* other = new FakeDevices("Other");
            other->names = { "Busy", "Works" };
            other->broken = true;
            devices.addAudioDeviceType(std::unique_ptr<juce::AudioIODeviceType>(other));
            devices.setCurrentAudioDeviceType("Other", true);
            test::runMessages(50);
            expect(output().isEmpty());
            expectEquals(devices.getCurrentAudioDeviceType(), juce::String("Other"));
            other->broken = false;
            setup = devices.getAudioDeviceSetup();
            setup.outputDeviceName = setup.inputDeviceName = "Works";
            expect(devices.setAudioDeviceSetup(setup, true).isEmpty());
            test::runMessages(50);
            expectEquals(output(), juce::String("Works"));
            s.audio().close();
        }

        beginTest("MIDI inputs open when plugged in, unless switched off");
        {
            MidiInputs inputs;
            std::set<juce::String> open;
            juce::StringArray opened;
            inputs.isOpen = [&](const juce::String& id) { return open.contains(id); };
            inputs.setOpen = [&](const juce::String& id, bool on) {
                if (on && id != "busy") { open.insert(id); opened.add(id); }
                else open.erase(id);
            };
            inputs.update({ "keys", "busy" });
            expect(open == std::set<juce::String> { "keys" });
            inputs.update({ "keys", "busy", "pads" });
            expect(open == std::set<juce::String> { "keys", "pads" });
            open.erase("pads"); // in the settings
            inputs.update({ "keys", "busy", "pads" });
            expect(inputs.switchedOff == juce::StringArray("pads"), "a busy device was not switched off");
            inputs.update({ "busy" });
            inputs.update({ "keys", "busy", "pads" });
            expect(open == std::set<juce::String> { "keys" });
            expectEquals(opened.joinIntoString(" "), juce::String("keys pads keys"), "opened again, as the old connection is dead");
            open.insert("pads");
            inputs.update({ "keys", "busy", "pads" });
            expect(inputs.switchedOff.isEmpty());
        }
    }

    void testPitchWheel() {
        beginTest("Recording the pitch wheel");
        {
            Session s;
            auto& engine = s.audioEngine();
            engine.prepare(48000.0);
            const auto first = s.project().channels.front().id, second = s.project().channels.back().id;
            s.setControl(second, "pitch", 3.0f);
            const auto pattern = s.currentPattern();
            juce::Array<juce::var> clips { makeArgs({ { "kind", "pattern" }, { "source", pattern }, { "track", s.project().tracks[0].id }, { "start", 0 }, { "length", 3840 * 4 } }) };
            s.run("clips.add", makeArgs({ { "clips", clips } }));
            const auto wheel = [&](int value) {
                s.audio().receiveMidi(juce::MidiMessage::pitchWheel(1, value));
                test::runMessages(80);
            };
            wheel(16383);
            s.selectChannel(second);
            wheel(16383); // not recording yet
            s.setRecordSource(Session::RecordSource::controls);
            s.setRecordArmed(true);
            s.togglePlay();
            process(engine, 100);
            test::runMessages(80); // notices the wheel that is already up
            const int up = (int) s.position();
            process(engine, 100);
            wheel(8192);
            const int down = (int) s.position();
            process(engine, 100);
            wheel(0);
            const int low = (int) s.position();
            process(engine, 100);
            s.selectChannel(first); // the wheel now bends this one
            test::runMessages(80);
            const int changed = (int) s.position();
            process(engine, 100);
            s.stop(); // with the wheel still held
            const auto& p = s.project();
            expectEquals((int) p.automations.size(), 2);
            expectEquals(p.findChannel(second)->pitch, 3.0f);
            expectEquals(p.findChannel(first)->pitch, 0.0f);
            for (const auto& a : p.automations) {
                const auto clip = std::find_if(p.clips->begin(), p.clips->end(), [&](const Clip& c) { return c.source == a.id && c.kind == ClipKind::automation; });
                expect(clip != p.clips->end() && a.param == "pitch");
                const auto at = [&](int tick) { return pitchSpec().denormalise(a.valueAt(tick - clip->start)); };
                if (a.target == second) {
                    expectWithinAbsoluteError(at(up + 500), 5.0f, 0.05f);
                    expectWithinAbsoluteError(at(down + 500), 3.0f, 0.05f);
                    expectWithinAbsoluteError(at(low + 500), 1.0f, 0.05f);
                    expectWithinAbsoluteError(at(changed + 500), 3.0f, 0.05f, "let go when the other channel was chosen");
                } else {
                    expectWithinAbsoluteError(at(changed + 500), -2.0f, 0.05f);
                    expectWithinAbsoluteError(at(100000), 0.0f, 0.05f, "in tune after the take");
                }
            }
            s.undo();
            expect(s.project().automations.empty(), "one step");
        }
    }

    void testTemplates() {
        beginTest("The demo song and all templates play without gaps, clipping or faults");
        {
            sonarium::Session session;
            auto songs = Templates::list();
            expect(songs.size() == 4);
            songs.push_back({ "Demo song", "demo-song.json", {} });
            for (const auto& song : songs) {
                const auto opened = session.newFromTemplate(song);
                expect(opened.wasOk(), song.name + ": " + opened.getErrorMessage());
                expect(! session.hasUnsavedChanges() && session.file() == juce::File() && session.projectStore().undoLabel().isEmpty(), song.name);
                RenderOptions options;
                options.maxTailSeconds = 0.0;
                OfflineRenderer renderer(session.project(), options, session.samples());
                const auto audio = renderer.renderToBuffer();
                expect(renderer.invalidBlocks() == 0, song.name);
                expect(audio.getMagnitude(0, audio.getNumSamples()) < 0.95f, song.name + " clips");
                expect(audio.getNumSamples() > 44100 * 10, song.name);
                for (int at = 0; at + 6 * 44100 <= audio.getNumSamples(); at += 88200) // the demo fades out
                    expect(audio.getRMSLevel(0, at, 88200) > 0.02f, song.name + " is silent after " + juce::String(at / 44100) + " s");

                if (! session.project().loopEnabled)
                    continue;
                // Played live, in uneven blocks and round and round, it must sound like the export
                auto& engine = session.audioEngine();
                engine.prepare(44100.0);
                engine.setProject(session.project());
                engine.seek(0);
                engine.play();
                const int bar = (int) (44100.0 * 60.0 / session.project().bpm * session.project().beatsPerBar);
                juce::AudioBuffer<float> live(2, bar * 24);
                juce::Random random(3);
                for (int done = 0; done < live.getNumSamples();) {
                    const int n = std::min(live.getNumSamples() - done, 1 + random.nextInt(1500));
                    float* to[] = { live.getWritePointer(0, done), live.getWritePointer(1, done) };
                    engine.process(to, 2, n);
                    done += n;
                }
                engine.stop();
                expect(engine.invalidBlocks() == 0, song.name);
                for (int i = 1; i < 24; ++i) { // the first bar of a repetition also holds the echoes of the last
                    const float exported = gainToDb(audio.getRMSLevel(0, i % 8 * bar, bar)), heard = gainToDb(live.getRMSLevel(0, i * bar, bar));
                    expectWithinAbsoluteError(heard, exported, i % 8 == 0 ? 4.0f : 2.5f, song.name + ", bar " + juce::String(i + 1));
                }
            }

            session.run("project.set", makeArgs({ { "title", "Finished song" }, { "bpm", 133.0 } }));
            expect(session.saveTemplate("  ").failed());
            expect(session.saveTemplate("My start").wasOk());
            expect(session.hasUnsavedChanges(), "saving a template does not save the project");
            const auto mine = Templates::list().back();
            expect(mine.name == "My start" && Templates::list().size() == 5);
            const auto channels = session.project().channels.size();
            session.newProject(true);
            expect(session.newFromTemplate(mine).wasOk());
            expect(session.project().bpm == 133.0 && session.project().title.isEmpty() && session.project().channels.size() == channels);
            expect(mine.file.deleteFile());
            expect(session.newFromTemplate(mine).failed() && session.project().channels.size() == channels, "a missing template changes nothing");
        }
    }

    void runTest() override {
        beginTest("Selection follows the project");
        {
            Session s;
            const auto id = s.addSampleChannel("factory:Drums/Rim.wav");
            expectEquals(s.currentChannel(), id);
            s.undo();
            expect(s.currentChannel() != id && s.project().findChannel(s.currentChannel()) != nullptr);
            s.newProject(true);
            expect(s.project().channels.empty() && s.currentChannel() == 0 && s.currentPattern() != 0);
            expect(! s.run("channel.set", makeArgs({ { "channel", 999999 }, { "volume", 1 } })).ok());
        }

        beginTest("A script is one step for undo and redo, or no step at all");
        {
            sonarium::Session s;
            const auto same = [](Project a, const Project& b) { a.nextId = b.nextId; return a == b; };
            const auto before = s.project();
            const auto good = s.runScript(juce::JSON::parse(R"([ ["project.set", { "bpm", 90 }] ])"), "Broken");
            expect(good.status.failed() && s.project() == before && s.projectStore().undoLabel().isEmpty());
            const auto done = s.runScript(juce::JSON::parse(R"([ ["project.set", { "bpm": 90 }], ["channel.add", { "instrument": "fm" }, "x"],
                ["pattern.write", { "parts": [{ "channel": "$x", "notes": "C5 E5 G5" }] }] ])"), "Compose");
            expect(done.status.wasOk() && done.executed == 3, done.status.getErrorMessage());
            const auto after = s.project();
            expect(after.bpm == 90.0 && s.projectStore().undoLabel() == "Compose");
            s.undo();
            expect(same(s.project(), before) && s.projectStore().undoLabel().isEmpty());
            s.redo();
            expect(same(s.project(), after));
            expect(s.runScript(juce::JSON::parse(R"([ ["project.set", { "bpm": 60 }], ["channel.remove", { "channel": 9999 }] ])"), "Broken").status.failed());
            expect(same(s.project(), after) && s.projectStore().undoLabel() == "Compose", "a failed script leaves nothing behind");
        }

        beginTest("Several steps are undone at once");
        {
            Session s;
            s.newProject(true);
            const auto start = s.project();
            for (const char* name : { "One", "Two", "Three" })
                s.run("pattern.add", makeArgs({ { "name", name } }));
            s.run("mixer.add", {});
            expect(s.projectStore().undoLabels(2) == juce::StringArray { "Add mixer track", "Add pattern" });
            s.undo(3);
            expectEquals((int) s.project().patterns.size(), 2);
            expectEquals(s.projectStore().redoLabels(9).size(), 3);
            s.redo(2);
            expectEquals((int) s.project().patterns.size(), 4);
            s.undo(50);
            expect(s.project().patterns == start.patterns && ! s.hasUnsavedChanges());
        }

        beginTest("Projects with the same ids do not share sound generators");
        {
            Session s;
            s.audioEngine().prepare(48000.0);
            s.newProject(true);
            const auto first = s.run("channel.add", makeArgs({ { "instrument", "sampler" } })).id();
            const auto device = s.project().findChannel(first)->instrument.id;
            s.newProject(true);
            const auto again = s.run("channel.add", makeArgs({ { "instrument", "synth" } })).id();
            expectEquals(s.project().findChannel(again)->instrument.id, device);
            s.playNote(again, 60, 0.8f, true);
            juce::AudioBuffer<float> out(2, 512);
            float peak = 0.0f;
            for (int i = 0; i < 20; ++i) {
                s.audioEngine().process(out.getArrayOfWritePointers(), 2, 512);
                peak = juce::jmax(peak, out.getMagnitude(0, 512));
            }
            expectGreaterThan(peak, 0.01f);
        }

        beginTest("Unsaved work is recovered after a crash");
        {
            juce::File leftover;
            const auto folder = appDataFolder().getChildFile("Recovery");
            folder.deleteRecursively();
            {
                Session s;
                s.run("project.set", makeArgs({ { "title", "Precious" } }));
                expect(s.hasUnsavedChanges());
                s.autosave();
                const auto files = folder.findChildFiles(juce::File::findFiles, false, "*.recovery");
                expectEquals(files.size(), 1);
                {
                    Session other;
                    expect(! other.findRecovery().has_value(), "a running instance's copy is left alone");
                }
                leftover = folder.getChildFile("crashed.recovery"); // a normal exit deletes the copy, a crash does not
                files[0].copyFileTo(leftover);
            }
            Session s;
            auto found = s.findRecovery();
            expect(found.has_value());
            if (found) {
                s.restore(std::move(*found));
                expectEquals(s.project().title, juce::String("Precious"));
                expect(s.hasUnsavedChanges());
                expect(! leftover.existsAsFile());
                expect(! s.findRecovery().has_value());
                const test::TemporaryFolder target;
                expect(s.save(target.file("Saved.sonarium")).wasOk());
                expectEquals(folder.getNumberOfChildFiles(juce::File::findFiles), 0, "saving makes the copy unnecessary");
            }
        }

        beginTest("Work survives a process that is killed");
        {
            appDataFolder().getChildFile("Recovery").deleteRecursively();
            juce::ChildProcess process;
            expect(process.start(juce::StringArray { juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName(), "--crash" }, 0));
            expect(process.waitForProcessToFinish(20000));
            expectEquals((int) process.getExitCode(), 3);
            Session s;
            const auto found = s.findRecovery();
            expect(found.has_value() && found->project.title == "Killed");
            s.discardRecovery();
        }

        beginTest("Damaged recovery copies and projects do not stop the program");
        {
            const auto folder = appDataFolder().getChildFile("Recovery");
            folder.createDirectory();
            folder.getChildFile("bad.recovery").replaceWithText("{ not json");
            Session s;
            expect(! s.findRecovery().has_value());
            const test::TemporaryFolder t;
            t.file("bad.sonarium").replaceWithText("[1, 2");
            const auto before = ProjectSerializer::toJson(s.project());
            expect(s.open(t.file("bad.sonarium")).failed());
            expect(ProjectSerializer::toJson(s.project()) == before, "a failed open keeps the current project");
            s.discardRecovery();
        }

        beginTest("Recording audio from synthetic input");
        {
            const test::TemporaryFolder folder;
            Recorder recorder;
            const auto file = folder.file("Take.wav");
            expect(recorder.start(file, 48000.0, 2).wasOk());
            juce::AudioBuffer<float> in(2, 480);
            for (int i = 0; i < 480; ++i) {
                in.setSample(0, i, 0.5f * (float) i / 480.0f);
                in.setSample(1, i, -0.25f);
            }
            for (int i = 0; i < 100; ++i) {
                recorder.write(in.getArrayOfReadPointers(), 2, 480);
                juce::Thread::sleep(1);
            }
            recorder.stop();
            expect(! recorder.lostAudio());
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
            expect(reader != nullptr);
            if (reader != nullptr) {
                expectEquals(reader->lengthInSamples, (juce::int64) 48000);
                juce::AudioBuffer<float> read(2, 48000);
                reader->read(&read, 0, 48000, 0, true, true);
                expectWithinAbsoluteError(read.getSample(0, 480 * 50 + 240), 0.25f, 0.001f);
                expectWithinAbsoluteError(read.getSample(1, 40000), -0.25f, 0.001f);
            }
        }

        beginTest("Recording notes played by hand");
        {
            Session s;
            const auto channel = s.project().channels.front().id;
            auto& engine = s.audioEngine();
            engine.prepare(48000.0);
            s.setSongMode(false);
            s.setRecordArmed(true);
            s.togglePlay();
            process(engine, 20);
            s.playNote(channel, 64, 0.7f, true);
            process(engine, 20);
            s.playNote(channel, 64, 0.0f, false);
            process(engine, 5);
            test::runMessages(150);
            s.stop();
            const auto& notes = s.project().findPattern(s.currentPattern())->notesFor(channel);
            expectEquals((int) notes.size(), 1);
            if (! notes.empty()) {
                expectEquals(notes.front().key, 64);
                // 20 blocks of 512 at 48 kHz and 120 bpm: 409.6 ticks
                expectWithinAbsoluteError(notes.front().start, 410, 12);
                expectWithinAbsoluteError(notes.front().length, 410, 12);
            }
            s.undo();
            expect(s.project().findPattern(s.currentPattern())->notesFor(channel).empty());
        }

        beginTest("Recording knob movements into automation clips");
        {
            Session s;
            auto& engine = s.audioEngine();
            engine.prepare(48000.0);
            const auto channel = s.project().channels.front().id;
            const auto insert = s.project().mixer[1].id;
            const auto delay = s.run("effect.add", makeArgs({ { "track", insert }, { "type", "delay" } })).id();
            const auto pattern = s.currentPattern();
            juce::Array<juce::var> clips { makeArgs({ { "kind", "pattern" }, { "source", pattern }, { "track", s.project().tracks[0].id }, { "start", 0 }, { "length", 3840 * 4 } }) };
            s.run("clips.add", makeArgs({ { "clips", clips } }));
            s.setControl(channel, "volume", 0.5f);
            s.setControl(delay, "mix", 0.1f);
            const auto before = s.project();

            s.setRecordSource(Session::RecordSource::controls);
            s.setRecordArmed(true);
            s.togglePlay();
            expect(s.isRecording() && s.songMode());
            process(engine, 94); // 48128 samples, two beats and a bit
            const int started = (int) s.position();
            for (int i = 1; i <= 40; ++i) { // a ramp of about 0.85 beats
                s.setControl(channel, "volume", 0.5f + 0.01f * (float) i, "drag");
                process(engine, 2);
            }
            process(engine, 60);
            s.setControl(delay, "mix", 0.7f);
            s.setControl(0, "bpm", 90.0f);
            process(engine, 10);
            s.stop();
            const auto& p = s.project();
            expectEquals((int) p.automations.size(), 3);
            expectEquals(p.findChannel(channel)->volume, 0.5f, "the value before the clip is back");
            expect(p.findDevice(delay)->params == before.findDevice(delay)->params && p.bpm == before.bpm);
            for (const auto& a : p.automations) {
                const auto clip = std::find_if(p.clips->begin(), p.clips->end(), [&](const Clip& c) { return c.source == a.id && c.kind == ClipKind::automation; });
                expect(clip != p.clips->end() && a.points->back().tick <= clip->length && a.points->front().tick == 0);
                if (a.target != channel)
                    continue;
                expect(clip->start <= started && clip->start > started - ticksPerStep - 1);
                expect(a.points->size() <= 6, "a straight movement needs few points, not " + juce::String(a.points->size()));
                const auto at = [&](int tick) { return volumeSpec().denormalise(a.valueAt(tick - clip->start)); };
                expectWithinAbsoluteError(at(started - 20), 0.5f, 0.02f);
                expectWithinAbsoluteError(at(started + 820), 0.7f, 0.02f); // 20 times 1024 samples at 25 per tick
                expectWithinAbsoluteError(at(started + 5000), 0.9f, 0.01f);
            }
            s.undo();
            expect(s.project().automations.empty(), "one step");
            s.setRecordArmed(false);

            // In a second take the hand leads over the curve that is there
            s.redo();
            s.setRecordArmed(true);
            s.togglePlay();
            process(engine, 200);
            s.setControl(channel, "volume", 0.0f);
            process(engine, 40);
            const auto peak = engine.channelState(channel)->meter.take();
            process(engine, 100);
            expect(engine.channelState(channel)->meter.take() == 0.0f, "silent although the curve says 0.9, " + juce::String(peak));
            s.stop();
            expectEquals((int) s.project().automations.size(), 4);
            s.setRecordArmed(false);

            // What is recorded over a curve replaces only that part of it
            s.run("clips.remove", makeArgs({ { "ids", idsOf(s, ClipKind::automation) } }));
            const auto line = s.run("automation.add", makeArgs({ { "target", channel }, { "param", "volume" }, { "points", juce::Array<juce::var> {
                makeArgs({ { "tick", 0 }, { "value", 0.2 } }), makeArgs({ { "tick", 3840 * 4 }, { "value", 0.4 } }) } } })).id();
            const auto addLine = [&](int start) {
                s.run("clips.add", makeArgs({ { "clips", juce::Array<juce::var> { makeArgs({ { "kind", "automation" }, { "source", line }, { "track", s.project().tracks[3].id }, { "start", start }, { "length", 3840 * 4 } }) } } }));
            };
            for (const int start : { 0, 1920 }) { // the older curve starts before the take, or in the middle of it
                addLine(start);
                auto old = s.project();
                s.setRecordArmed(true);
                s.seek(960);
                s.togglePlay();
                for (int i = 0; i < 12; ++i) {
                    process(engine, 10);
                    s.setControl(channel, "volume", 1.0f + 0.01f * (float) i, "over");
                }
                s.stop();
                s.setRecordArmed(false);
                std::vector<Clip> parts;
                for (const auto& c : *s.project().clips)
                    if (c.kind == ClipKind::automation)
                        parts.push_back(c);
                std::sort(parts.begin(), parts.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
                expectEquals((int) parts.size(), start == 0 ? 3 : 2);
                for (size_t i = 1; i < parts.size(); ++i)
                    expect(parts[i - 1].end() <= parts[i].start, "no two curves at once");
                expect(parts.back().source == line && parts.back().end() == start + 3840 * 4 && parts.back().offset == parts.back().start - start, "the rest goes on where it was");
                const auto& take = parts[parts.size() - 2];
                expect(take.source != line && take.start < 1920 && take.end() > 1920);
                s.undo();
                expect(*s.project().clips == *old.clips && s.project().automations == old.automations, "the curves are back in one step");
                s.undo();
                old.nextId = s.project().nextId; // ids are not used again
                expect(s.project() == old, "and the knob in another");
                s.run("clips.remove", makeArgs({ { "ids", idsOf(s, ClipKind::automation) } }));
            }
        }

        testPitchWheel();
        testDevicesComeAndGo();

        beginTest("A knob of a MIDI device moves what it is linked to");
        {
            Session s;
            const auto channel = s.project().channels.front().id;
            const auto device = s.project().channels.back().instrument.id; // the synth
            const auto turn = [&](int number, int value) {
                s.audio().receiveMidi(juce::MidiMessage::controllerEvent(3, number, value));
                test::runMessages(100);
            };
            turn(21, 100);
            expect(s.project().controllers.empty(), "nothing is linked by itself");
            s.learnController(channel, "volume");
            turn(21, 5);
            expect(! s.isLearningController() && s.project().controllers.size() == 1);
            s.learnController(device, "cutoff");
            turn(21, 5);
            const float before = s.project().findChannel(channel)->volume;
            for (int value : { 10, 60, 127 })
                turn(21, value);
            expectWithinAbsoluteError(s.project().findChannel(channel)->volume, volumeSpec().max, 0.001f);
            expectWithinAbsoluteError(s.project().findDevice(device)->params[synth::cutoff], 20000.0f, 1.0f);
            turn(22, 0);
            expectWithinAbsoluteError(s.project().findChannel(channel)->volume, volumeSpec().max, 0.001f);
            s.undo();
            expectEquals(s.project().findChannel(channel)->volume, before, "one movement is one step");
            const auto json = ProjectSerializer::toJson(s.project());
            Project read;
            expect(ProjectSerializer::fromJson(json, read).wasOk() && read == s.project() && read.controllers.size() == 2);
            s.run("controller.unlink", makeArgs({ { "target", channel }, { "param", "volume" } }));
            s.run("channel.remove", makeArgs({ { "channel", s.project().channels.back().id } }));
            expect(s.project().controllers.empty(), "links go with what they control");
            s.learnController(channel, "pan");
            s.learnController(channel, "pan");
            expect(! s.isLearningController(), "asking twice gives up");
        }

        beginTest("The sustain pedal holds notes");
        {
            Session s;
            auto& engine = s.audioEngine();
            engine.prepare(48000.0);
            s.selectChannel(s.project().channels.back().id);
            const auto level = [&] {
                process(engine, 100); // longer than the release
                s.audioEngine().channelState(s.currentChannel())->meter.take();
                process(engine, 4);
                return s.audioEngine().channelState(s.currentChannel())->meter.take();
            };
            const auto send = [&](const juce::MidiMessage& m) { s.audio().receiveMidi(m); };
            send(juce::MidiMessage::noteOn(1, 60, 0.8f));
            send(juce::MidiMessage::controllerEvent(1, 64, 127));
            send(juce::MidiMessage::noteOff(1, 60));
            expect(level() > 0.01f, "held by the pedal");
            send(juce::MidiMessage::noteOn(1, 64, 0.8f));
            send(juce::MidiMessage::controllerEvent(1, 64, 0));
            expect(level() > 0.01f, "the key is still down");
            send(juce::MidiMessage::noteOff(1, 64));
            expect(level() == 0.0f, "silent");
            send(juce::MidiMessage::controllerEvent(1, 64, 127)); // unplugged with the pedal down
            s.silence();
            send(juce::MidiMessage::noteOn(1, 60, 0.8f));
            send(juce::MidiMessage::noteOff(1, 60));
            expect(level() == 0.0f, "silencing also lets go of the pedal");

            const auto held = s.currentChannel();
            send(juce::MidiMessage::noteOn(1, 60, 0.8f));
            expect(level() > 0.01f);
            s.selectChannel(s.project().channels.front().id);
            send(juce::MidiMessage::noteOff(1, 60));
            s.selectChannel(held);
            expect(level() == 0.0f, "a key lets go of the channel it began to play");

            send(juce::MidiMessage::pitchWheel(1, 16383));
            expectWithinAbsoluteError(engine.midiBend.load(), 2.0f, 0.001f);
            send(juce::MidiMessage::pitchWheel(1, 0));
            expectWithinAbsoluteError(engine.midiBend.load(), -2.0f, 0.001f);
            s.silence();
            expectWithinAbsoluteError(engine.midiBend.load(), 0.0f, 0.0f, "unplugged while bent");
        }

        beginTest("Preferences survive a restart");
        {
            {
                Session s;
                expect(! s.preferences().black(), "glass unless the user wants it otherwise");
                s.preferences().setAero(false);
                s.preferences().setBlack(true);
                s.preferences().setSampleFolders({ "C:\\One", "C:\\Two" });
            }
            Session s;
            expect(! s.preferences().aero() && s.preferences().black());
            expectEquals(s.preferences().sampleFolders().size(), 2);
            s.preferences().setAero(true);
            s.preferences().setBlack(false);
            s.preferences().setSampleFolders({});
        }

        beginTest("Every factory sound is there, audible and ends quietly");
        {
            Session s;
            const auto files = FactoryContent::folder().findChildFiles(juce::File::findFiles, true, "*.wav");
            expect(files.size() >= 40, juce::String(files.size()));
            for (const auto& file : files) {
                const auto data = s.samples().getNow(FactoryContent::pathFor(file));
                expect(data != nullptr && data->length() > 1000, file.getFileName());
                if (data == nullptr)
                    continue;
                const float peak = data->audio.getMagnitude(0, data->length());
                expect(peak > 0.8f && peak < 0.95f, file.getFileName() + " " + juce::String(peak));
                if (! file.getFileName().contains("BPM"))
                    expect(std::abs(data->audio.getSample(0, data->length() - 1)) < 0.01f, file.getFileName());
            }
            // The loops tell their tempo by name and length, and the slicer finds their hits
            for (const auto& [path, bpm] : { std::pair<const char*, double> { "factory:Loops/Meadow Beat 100 BPM.wav", 100.0 }, { "factory:Loops/Shore Groove 120 BPM.wav", 120.0 } }) {
                const auto data = s.samples().getNow(path);
                expectWithinAbsoluteError(data->seconds(), 8.0 * 60.0 / bpm, 0.001);
                const auto slices = slicesFor(*data, findDeviceType("slicer")->defaults());
                expect(slices.count >= 10 && slices.count <= 40, juce::String(slices.count) + " slices");
            }
        }

        beginTest("Sounds that were only tried out do not fill the memory");
        {
            Session s;
            auto& library = s.samples();
            const juce::String used = "factory:Drums/Kick Deep.wav", tried = "factory:Drums/Crash.wav";
            for (const auto& sample : s.project().samples)
                library.getNow(sample.path);
            s.audioEngine().refresh();
            const auto* kick = library.getNow(used).get();
            library.getNow(tried);
            library.releaseUnused(100 << 20);
            expect(library.state(tried) == SampleLibrary::State::ready, "a few may stay");
            library.releaseUnused(1000);
            expect(library.state(tried) != SampleLibrary::State::ready);
            expect(library.state(used) == SampleLibrary::State::ready && library.getNow(used).get() == kick, "what the project plays stays");
            expect(library.getNow(tried) != nullptr, "loads again");
        }

        beginTest("Slicing a file is one step and fits the tempo");
        {
            Session s;
            s.newProject(false);
            const auto before = s.project();
            s.sliceFile("factory:Nature/Wind Chimes.wav");
            expectEquals((int) s.project().patterns.size(), (int) before.patterns.size() + 1);
            expectEquals(s.project().patterns.back().name, juce::String("Wind Chimes"));
            const auto channel = s.project().channels.back(); // copies, since edits replace the project
            expect(channel.instrument.type == "slicer" && s.currentChannel() == channel.id);
            const auto notes = s.project().findPattern(s.currentPattern())->notesFor(channel.id);
            expect(! notes.empty() && notes.front().start == 0 && notes.front().key == 60);
            expectEquals(notes.back().end() % ticksPerBeat, 0, "the loop ends on a beat");
            s.sliceToPattern(channel.id);
            expectEquals(s.project().findPattern(s.currentPattern())->notesFor(channel.id).size(), notes.size(), "slicing again replaces the notes");
            while (s.projectStore().undoLabel() == "Slice loop")
                s.undo();
            auto restored = s.project();
            restored.nextId = before.nextId; // ids are never used twice
            expect(restored == before);
        }

        beginTest("Clips are rendered to an audio clip that sounds the same");
        {
            test::TemporaryFolder temp;
            Session s;
            s.audioEngine().prepare(48000.0);
            s.newProject(true);
            const auto insert = s.run("mixer.add", {}).id();
            s.run("effect.add", makeArgs({ { "track", insert }, { "type", "saturator" } }));
            s.run("effect.add", makeArgs({ { "track", s.project().master().id }, { "type", "limiter" }, { "params", makeArgs({ { "gain", 6 } }) } }));
            const auto channel = s.addSampleChannel("factory:Drums/Kick Deep.wav");
            s.run("channel.set", makeArgs({ { "channel", channel }, { "mixerTrack", insert } }));
            s.run("step.set", makeArgs({ { "pattern", s.currentPattern() }, { "channel", channel }, { "step", 0 }, { "on", true } }));
            s.run("step.set", makeArgs({ { "pattern", s.currentPattern() }, { "channel", channel }, { "step", 6 }, { "on", true } }));
            const auto trackIds = [&](int i) { return s.project().tracks[(size_t) i].id; };
            const auto clips = s.run("clips.add", makeArgs({ { "clips", juce::Array<juce::var> {
                makeArgs({ { "kind", "pattern" }, { "source", s.currentPattern() }, { "track", trackIds(0) }, { "start", 3840 }, { "length", 3840 } }),
                makeArgs({ { "kind", "pattern" }, { "source", s.currentPattern() }, { "track", trackIds(1) }, { "start", 0 }, { "length", 960 } }) } } }));
            expect(clips.ok(), clips.error());
            const auto first = (int) clips.output["ids"][0], other = (int) clips.output["ids"][1];
            expect(s.save(temp.file("song.sonarium")).wasOk());
            s.setSongMode(true);
            const auto listen = [&] {
                RenderOptions options;
                options.sampleRate = 48000.0;
                return OfflineRenderer(s.project(), options, s.samples()).renderToBuffer();
            };
            const auto before = listen();
            const auto undoable = s.projectStore().undoLabel();
            s.renderClips({ first });
            expect(s.isRenderingClips());
            for (int i = 0; i < 200 && s.isRenderingClips(); ++i)
                test::runMessages(20);
            expect(! s.isRenderingClips());
            const auto* made = s.project().clips->size() == 3 ? &*std::find_if(s.project().clips->begin(), s.project().clips->end(), [](const Clip& c) { return c.kind == ClipKind::audio; }) : nullptr;
            expect(made != nullptr && made->start == 3840 && made->length >= 3840 && made->track != trackIds(0));
            expect(s.project().findClip(first)->mute && ! s.project().findClip(other)->mute);
            expect(juce::File(s.project().samples.back().path).isAChildOf(temp.folder), "the file belongs to the project");
            const auto after = listen();
            float difference = 0.0f;
            for (int i = 0; i < std::min(before.getNumSamples(), after.getNumSamples()); ++i)
                difference = std::max(difference, std::abs(before.getSample(0, i) - after.getSample(0, i)));
            expect(before.getMagnitude(0, before.getNumSamples()) > 0.1f && difference < 0.002f, "difference " + juce::String(difference));
            s.undo();
            expect(s.project().clips->size() == 2 && ! s.project().findClip(first)->mute, "one undo step");
            expectEquals(s.projectStore().undoLabel(), undoable);
            s.renderClips({});
            expect(! s.isRenderingClips(), "nothing to render");
            s.renderClips({ first });
            s.newProject(true); // while it works
            expect(! s.isRenderingClips() && s.project().clips->empty());
        }

        testTemplates();

        beginTest("MIDI files of any length are imported completely, damaged ones do no harm");
        {
            const test::TemporaryFolder folder;
            const auto file = folder.file("Long song.mid");
            juce::MidiFile midi;
            midi.setTicksPerQuarterNote(480);
            const int bars = 150;
            for (int t = 0; t < 2; ++t) {
                juce::MidiMessageSequence track;
                for (int i = 0; i < bars * 4; ++i) { // the second track is silent for most of the song
                    if (t == 1 && i < bars * 3)
                        continue;
                    track.addEvent(juce::MidiMessage::noteOn(t + 1, 40 + i % 30, 0.8f), i * 480);
                    track.addEvent(juce::MidiMessage::noteOff(t + 1, 40 + i % 30), i * 480 + 300);
                }
                midi.addTrack(track);
            }
            {
                juce::FileOutputStream stream(file);
                midi.writeTo(stream);
            }
            Session s;
            const auto channels = s.project().channels.size(), patterns = s.project().patterns.size();
            s.run("clips.add", makeArgs({ { "clips", juce::Array<juce::var> { makeArgs({ { "kind", "pattern" }, { "source", s.currentPattern() }, { "track", s.project().tracks[0].id }, { "start", 0 }, { "length", 960 * 6 } }) } } }));
            const auto before = s.project();
            expect(s.importMidi(file).wasOk());
            expectEquals(s.project().patterns.size(), patterns + 3, "64, 64 and 22 bars");
            expectEquals(s.project().channels.size(), channels + 2);
            const auto notes = MidiFiles::arrangedNotes(s.project(), s.project().channels[channels].id);
            expectEquals((int) notes.size(), bars * 4);
            const int start = 3840 * 2; // the next bar after the song
            bool exact = true;
            for (int i = 0; i < (int) notes.size(); ++i)
                exact &= notes[(size_t) i].start == start + i * 960 && notes[(size_t) i].length == 600 && notes[(size_t) i].key == 40 + i % 30;
            expect(exact, "every note is where it was");
            expectEquals((int) MidiFiles::arrangedNotes(s.project(), s.project().channels.back().id).size(), bars);
            s.undo();
            expect(*s.project().clips == *before.clips && s.project().patterns.size() == patterns, "one step");

            juce::MemoryBlock whole;
            file.loadFileAsData(whole);
            juce::Random random(4);
            int opened = 0;
            for (int i = 0; i < 300; ++i) {
                auto broken = whole;
                for (int k = 1 + random.nextInt(12); --k >= 0;)
                    broken[(size_t) random.nextInt((int) broken.getSize())] = (char) random.nextInt(256);
                if (i % 5 == 0)
                    broken.setSize((size_t) random.nextInt((int) broken.getSize()));
                const auto bad = folder.file("bad.mid");
                bad.replaceWithData(broken.getData(), broken.getSize());
                if (s.importMidi(bad).wasOk()) {
                    ++opened;
                    Project again;
                    expect(ProjectSerializer::fromVar(ProjectSerializer::toVar(s.project()), again).wasOk() && again == s.project(), "damaged file " + juce::String(i));
                    s.undo();
                }
            }
            expect(opened > 50, "most still open: " + juce::String(opened));
        }

        beginTest("Presets");
        for (const auto& type : deviceTypes()) {
            for (const auto& preset : Presets::list(type.id)) {
                test::Session s;
                const auto id = type.kind == DeviceType::Kind::instrument
                                  ? s.project().findChannel(s.run("channel.add", makeArgs({ { "instrument", type.id } })).id())->instrument.id
                                  : s.run("effect.add", makeArgs({ { "track", s.project().master().id }, { "type", type.id } })).id();
                const auto result = s.run("device.set", Presets::argsFor(*s.project().findDevice(id), preset));
                expect(result.ok(), type.id + " / " + preset.name + ": " + result.error());
            }
        }
        {
            test::Session s;
            s.run("channel.add", makeArgs({ { "instrument", "synth" }, { "params", makeArgs({ { "cutoff", 777 } }) } }));
            const auto device = s.project().channels.back().instrument;
            const auto count = Presets::list("synth").size();
            expect(Presets::save(device, "My sound").wasOk());
            const auto presets = Presets::list("synth");
            expectEquals(presets.size(), count + 1);
            const auto mine = std::find_if(presets.begin(), presets.end(), [](const auto& p) { return p.name == "My sound"; });
            expect(mine != presets.end() && (int) mine->params["cutoff"] == 777);
        }

        beginTest("Scales");
        {
            const auto& major = *std::find_if(scaleTypes().begin(), scaleTypes().end(), [](const auto& s) { return juce::String(s.name).containsIgnoreCase("major"); });
            for (int key : { 60, 62, 64, 65, 67, 69, 71, 72 })
                expect(isInScale(key, 0, major));
            for (int key : { 61, 63, 66, 68, 70 })
                expect(! isInScale(key, 0, major));
            expect(isInScale(66, 7, major) && ! isInScale(65, 7, major), "G major has F sharp");
            for (int key = 0; key < 128; ++key)
                expect(isInScale(nearestInScale(key, 3, major), 3, major) && std::abs(nearestInScale(key, 3, major) - key) <= 1);
        }
    }
};
static SessionTests sessionTests;
