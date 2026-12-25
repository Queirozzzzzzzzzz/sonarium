#include "TestSupport.h"

#include "app/Session.h"
#include "audio/OfflineRenderer.h"
#include "audio/Slices.h"
#include "modules/piano_roll/Scales.h"
#include "project/FactoryContent.h"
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

        beginTest("Preferences survive a restart");
        {
            {
                Session s;
                s.preferences().setAero(false);
                s.preferences().setSampleFolders({ "C:\\One", "C:\\Two" });
            }
            Session s;
            expect(! s.preferences().aero());
            expectEquals(s.preferences().sampleFolders().size(), 2);
            s.preferences().setAero(true);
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
