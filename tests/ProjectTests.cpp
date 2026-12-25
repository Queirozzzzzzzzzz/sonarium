#include "TestSupport.h"

#include "project/FactoryContent.h"
#include "project/MidiFiles.h"
#include "project/ProjectFile.h"

using namespace sonarium;
using juce::var;

/** A project that uses every kind of entity. */
static void fillProject(test::Session& s) {
    s.run("project.set", makeArgs({ { "title", juce::String::fromUTF8("Canção") }, { "bpm", 127.35 }, { "swing", 0.3 }, { "key", "D" }, { "scale", "Phrygian dominant" },
                                    { "loopEnabled", true }, { "loopStart", 0 }, { "loopEnd", 7680 } }));
    for (int i = 0; i < 40; ++i)
        s.addNote(s.pattern(), s.channel(i % 5), i * 97, 40 + i, 33 + i, 0.013f * (float) i);
    const auto effect = s.run("effect.add", makeArgs({ { "track", s.project().mixer[2].id }, { "type", "delay" }, { "params", makeArgs({ { "feedback", 0.61 } }) } })).id();
    s.run("effect.add", makeArgs({ { "track", s.project().master().id }, { "type", "plugin" }, { "pluginId", "VST3-x" }, { "pluginName", "X" }, { "pluginState", "QUJD" } }));
    const auto automation = s.run("automation.add", makeArgs({ { "target", effect }, { "param", "mix" }, { "points", juce::Array<var> {
        makeArgs({ { "tick", 0 }, { "value", 0.1 } }), makeArgs({ { "tick", 1000 }, { "value", 0.9 }, { "curve", -0.5 } }) } } })).id();
    s.addClip("pattern", s.pattern(), s.track(0), 0, 7680);
    s.addClip("automation", automation, s.track(1), 960, 4000);
    const auto sample = s.run("sample.add", makeArgs({ { "path", "factory:Nature/Ocean Wave.wav" } })).id();
    s.addClip("audio", sample, s.track(2), 500, 9000);
    s.run("channel.set", makeArgs({ { "channel", s.channel(2) }, { "cutGroup", 3 } }));
}

struct ProjectTests : juce::UnitTest {
    ProjectTests() : UnitTest("Project files", "Project") {}

    void runTest() override {
        beginTest("Saving and loading gives an identical project");
        {
            test::Session s;
            fillProject(s);
            test::TemporaryFolder dir;
            const auto file = dir.file("Song.sonarium");
            const auto saved = ProjectFile::save(s.project(), file);
            expect(saved.wasOk(), saved.getErrorMessage());
            Project loaded;
            const auto result = ProjectFile::load(file, loaded);
            expect(result.wasOk(), result.getErrorMessage());
            expect(loaded == s.project());
            expect(ProjectFile::missingSamples(loaded).empty(), "factory samples resolve");
            expectEquals(dir.folder.getNumberOfChildFiles(juce::File::findFiles), 1, "no temporary files left");
        }

        beginTest("Damaged and foreign files are refused");
        {
            Project p;
            expect(ProjectSerializer::fromJson("{ \"format\": ", p).failed());
            expect(ProjectSerializer::fromJson("{}", p).failed());
            expect(ProjectSerializer::fromJson(R"({"format":"sonarium-project","version":999})", p).failed());
        }

        beginTest("Incomplete or inconsistent projects are repaired");
        {
            Project p;
            expect(ProjectSerializer::fromJson(R"({"format":"sonarium-project","version":1})", p).wasOk());
            expect(p.mixer.size() == 1 && p.patterns.size() == 1 && p.tracks.size() == 1);
            expect(p.key == 0 && p.scale.isEmpty(), "older files have no scale");
            expect(ProjectSerializer::fromJson(R"({"format":"sonarium-project","version":1,"key":"H","scale":"Strange"})", p).wasOk() && p.key == 0 && p.scale.isEmpty());

            test::Session s;
            fillProject(s);
            auto broken = ProjectSerializer::toVar(s.project());
            for (auto& c : *broken["channels"].getArray())
                c.getDynamicObject()->setProperty("mixerTrack", 4242);
            broken["mixer"][1].getDynamicObject()->setProperty("output", s.project().mixer[2].id);
            broken["mixer"][2].getDynamicObject()->setProperty("output", s.project().mixer[1].id);
            broken["clips"][0].getDynamicObject()->setProperty("source", 4242);
            broken["patterns"][0]["parts"][0]["notes"][0].getDynamicObject()->setProperty("id", s.project().channels[0].id);
            broken.getDynamicObject()->setProperty("nextId", 1);
            expect(ProjectSerializer::fromVar(broken, p).wasOk());
            expect(p.channels[0].mixerTrack == p.master().id);
            expect(p.clips->size() == s.project().clips->size() - 1);
            for (const auto& t : p.mixer)
                expect(t.id == p.master().id || ! edit::createsFeedback(p, t.id, t.output));
            expect(p.nextId > s.project().clips->back().id, "ids are never reused");
        }

        beginTest("Samples travel with the project folder");
        {
            test::TemporaryFolder dir;
            const auto source = dir.file("elsewhere/My Kick.wav");
            source.getParentDirectory().createDirectory();
            FactoryContent::resolve("factory:Drums/Rim.wav").copyFileTo(source);
            test::Session s;
            s.run("channel.set", makeArgs({ { "channel", s.channel(0) }, { "sample", source.getFullPathName() } }));
            auto p = s.project();
            expect(ProjectFile::saveWithSamples(p, dir.file("a/Song.sonarium")).wasOk());
            source.deleteFile();
            expect(dir.file("a").moveFileTo(dir.file("b")));
            Project loaded;
            expect(ProjectFile::load(dir.file("b/Song.sonarium"), loaded).wasOk());
            expect(ProjectFile::missingSamples(loaded).empty());

            dir.file("b/Song samples/My Kick.wav").deleteFile();
            expect(ProjectFile::load(dir.file("b/Song.sonarium"), loaded).wasOk(), "loads despite a missing sample");
            expectEquals((int) ProjectFile::missingSamples(loaded).size(), 1);

            // Found again in a sample folder by its exact name; commas mean something else in search patterns
            for (const juce::String name : { "Kick, hard.wav", "Plain.wav" }) {
                const auto original = dir.file("c/" + name);
                original.getParentDirectory().createDirectory();
                FactoryContent::resolve("factory:Drums/Rim.wav").copyFileTo(original);
                p.samples.back().path = original.getFullPathName();
                expect(ProjectFile::save(p, dir.file("d/Song.sonarium")).wasOk());
                const auto moved = dir.file("pack/deep/" + name);
                moved.getParentDirectory().createDirectory();
                dir.file("pack/hard.wav").replaceWithText("not this one");
                expect(original.moveFileTo(moved));
                expect(ProjectFile::load(dir.file("d/Song.sonarium"), loaded, { dir.file("pack").getFullPathName() }).wasOk());
                expectEquals(loaded.samples.back().path, moved.getFullPathName());
            }
        }
    }
};
static ProjectTests projectTests;

struct MidiTests : juce::UnitTest {
    MidiTests() : UnitTest("MIDI files", "Midi") {}

    void runTest() override {
        test::TemporaryFolder dir;
        const auto file = dir.file("out.mid");

        beginTest("A pattern survives export and import");
        {
            test::Session s;
            s.run("project.set", makeArgs({ { "bpm", 140.0 } }));
            for (int i = 0; i < 16; ++i)
                s.addNote(s.pattern(), s.channel(4), i * 240, 48 + i, 200, (float) (i + 1) / 127.0f);
            s.addNote(s.pattern(), s.channel(0), 960);
            expect(MidiFiles::writePattern(s.project(), s.project().patterns[0], file).wasOk());
            MidiFiles::Content content;
            const auto result = MidiFiles::read(file, content);
            expect(result.wasOk(), result.getErrorMessage());
            expectWithinAbsoluteError(content.bpm, 140.0, 0.01);
            expectEquals((int) content.tracks.size(), 2);
            expectEquals(content.tracks[1].name, juce::String("Aqua Synth"));
            const auto& original = s.project().patterns[0].notesFor(s.channel(4));
            expectEquals(content.tracks[1].notes.size(), original.size());
            for (size_t i = 0; i < original.size(); ++i) {
                const auto& a = original[i];
                const auto& b = content.tracks[1].notes[i];
                expect(a.start == b.start && a.length == b.length && a.key == b.key && std::abs(a.velocity - b.velocity) < 0.005f);
            }
        }

        beginTest("Song export repeats and trims patterns like the playlist");
        {
            test::Session s;
            s.addNote(s.pattern(), s.channel(0), 0);
            s.addNote(s.pattern(), s.channel(0), 1920);
            s.addClip("pattern", s.pattern(), s.track(), 3840, 3840 + 1920);
            const auto notes = MidiFiles::arrangedNotes(s.project(), s.channel(0));
            expectEquals((int) notes.size(), 3);
            expect(notes[0].start == 3840 && notes[1].start == 5760 && notes[2].start == 7680);
        }

        beginTest("Bad files are reported");
        {
            file.replaceWithText("not midi");
            MidiFiles::Content content;
            expect(MidiFiles::read(file, content).failed());
            test::Session s;
            expect(MidiFiles::writePattern(s.project(), s.project().patterns[0], file).failed(), "nothing to export");
        }
    }
};
static MidiTests midiTests;
