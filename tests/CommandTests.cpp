#include "TestSupport.h"

#include "ai/CommandScript.h"
#include "ai/Describe.h"
#include "commands/Notation.h"

using namespace sonarium;
using juce::var;

struct CommandTests : juce::UnitTest {
    CommandTests() : UnitTest("Commands", "Commands") {}

    void runTest() override {
        beginTest("Every command has a description, a label and a unique name");
        juce::StringArray names;
        for (const auto& c : CommandRegistry::instance().all()) {
            expect(c.description.isNotEmpty() && c.label.isNotEmpty(), c.name);
            expect(names.addIfNotAlreadyThere(c.name), c.name);
        }
        expect(CommandRegistry::instance().describe()["commands"].size() == names.size());

        beginTest("Invalid calls are rejected and change nothing");
        {
            test::Session s;
            const auto before = s.project();
            const auto channel = s.channel(0);
            expect(! s.run("no.such", {}).ok());
            expect(! s.run("channel.set", makeArgs({ { "volume", 0.5 } })).ok(), "missing id");
            expect(! s.run("channel.set", makeArgs({ { "channel", channel }, { "volume", 9.0 } })).ok(), "range");
            expect(! s.run("channel.set", makeArgs({ { "channel", channel }, { "cutGroup", 17 } })).ok(), "whole number range");
            expect(! s.run("channel.set", makeArgs({ { "channel", channel }, { "volume", "loud" } })).ok(), "type");
            expect(! s.run("channel.set", makeArgs({ { "channel", channel }, { "volum", 0.5 } })).ok(), "unknown argument");
            expect(! s.run("channel.set", makeArgs({ { "channel", 99999 }, { "volume", 0.5 } })).ok(), "unknown id");
            expect(! s.run("channel.add", makeArgs({ { "instrument", "tuba" } })).ok(), "choice");
            expect(! s.addNote(s.pattern(), channel, 0, 200).ok(), "nested range");
            expect(! s.run("device.set", makeArgs({ { "device", s.project().channels[4].instrument.id },
                                                     { "params", makeArgs({ { "cutoff", 1.0e9 } }) } })).ok(), "device range");
            expect(s.project() == before);
            expect(! s.store.isModified());
            expect(s.store.undoLabel().isEmpty());
        }

        beginTest("Undo and redo restore exact states");
        {
            test::Session s;
            std::vector<Project> states { s.project() };
            const auto step = [&](const CommandResult& r) { expect(r.ok(), r.error()); states.push_back(s.project()); };
            step(s.addNote(s.pattern(), s.channel(4), 0, 64));
            step(s.run("channel.set", makeArgs({ { "channel", s.channel(0) }, { "volume", 0.25 } })));
            step(s.run("effect.add", makeArgs({ { "track", s.project().mixer[1].id }, { "type", "reverb" } })));
            step(s.addClip("pattern", s.pattern(), s.track(), 0, 3840));
            step(s.run("channel.remove", makeArgs({ { "channel", s.channel(4) } })));
            const auto same = [](Project a, const Project& b) { a.nextId = b.nextId; return a == b; };
            for (int i = (int) states.size() - 2; i >= 0; --i) {
                expect(s.store.undo());
                expect(same(s.project(), states[(size_t) i]), "undo to " + juce::String(i));
            }
            expect(! s.store.undo());
            expect(! s.store.isModified(), "back at the saved state");
            for (size_t i = 1; i < states.size(); ++i) {
                expect(s.store.redo());
                expect(same(s.project(), states[i]), "redo to " + juce::String((int) i));
            }
        }

        beginTest("Edits with one merge key are one undo step");
        {
            test::Session s;
            for (int i = 1; i <= 20; ++i)
                s.run("channel.set", makeArgs({ { "channel", s.channel(0) }, { "volume", i * 0.05 } }), "drag1");
            s.run("channel.set", makeArgs({ { "channel", s.channel(0) }, { "volume", 0.1 } }), "drag2");
            expect(s.store.undo());
            expectWithinAbsoluteError(s.project().channels[0].volume, 1.0f, 1.0e-6f);
            expect(s.store.undo());
            expectWithinAbsoluteError(s.project().channels[0].volume, 0.8f, 1.0e-6f);
            expect(! s.store.undo());
        }

        beginTest("Transactions preview, roll back and commit as one step");
        {
            test::Session s;
            const auto before = s.project();
            s.store.beginTransaction("Proposal");
            s.addNote(s.pattern(), s.channel(0), 0);
            s.addNote(s.pattern(), s.channel(1), 960);
            expect(! (s.project() == before), "preview is visible");
            s.store.rollbackTransaction();
            expect(s.project() == before);
            expect(! s.store.isModified());

            s.store.beginTransaction("Proposal");
            s.addNote(s.pattern(), s.channel(0), 0);
            s.addNote(s.pattern(), s.channel(1), 960);
            s.store.commitTransaction();
            expectEquals(s.store.undoLabel(), juce::String("Proposal"));
            s.store.undo();
            expect(s.project().patterns[0].notes.empty());
        }

        beginTest("Steps are notes");
        {
            test::Session s;
            const auto args = [&](bool on) { return makeArgs({ { "pattern", s.pattern() }, { "channel", s.channel(0) }, { "step", 4 }, { "on", on } }); };
            expect(s.run("step.set", args(true)).ok());
            expect(s.run("step.set", args(true)).ok());
            const auto& notes = s.project().patterns[0].notesFor(s.channel(0));
            expectEquals((int) notes.size(), 1);
            expectEquals(notes[0].start, 4 * ticksPerStep);
            expect(s.run("step.set", args(false)).ok());
            expect(s.project().patterns[0].notesFor(s.channel(0)).empty());
        }

        beginTest("Notes: edit, quantize, remove");
        {
            test::Session s;
            const auto id = s.addNote(s.pattern(), s.channel(4), 250, 60, 200).output["ids"][0];
            const auto edit = [&](var note) { return s.run("notes.set", makeArgs({ { "pattern", s.pattern() }, { "channel", s.channel(4) }, { "notes", juce::Array<var> { note } } })); };
            expect(edit(makeArgs({ { "id", id }, { "key", 67 } })).ok());
            expect(! edit(makeArgs({ { "id", 123456 }, { "key", 67 } })).ok());
            expect(s.run("notes.quantize", makeArgs({ { "pattern", s.pattern() }, { "channel", s.channel(4) }, { "grid", 240 }, { "lengths", true } })).ok());
            const auto n = s.project().patterns[0].notesFor(s.channel(4))[0];
            expect(n.start == 240 && n.length == 240 && n.key == 67);
            expect(s.run("notes.remove", makeArgs({ { "pattern", s.pattern() }, { "channel", s.channel(4) }, { "ids", juce::Array<var> { id } } })).ok());
            expect(s.project().patterns[0].notes.empty());
        }

        beginTest("Removing things removes what depends on them");
        {
            test::Session s;
            const auto channel = s.channel(4);
            s.addNote(s.pattern(), channel, 0);
            const auto automation = s.run("automation.add", makeArgs({ { "target", s.project().channels[4].instrument.id }, { "param", "cutoff" } })).id();
            expect(automation > 0);
            expect(s.addClip("automation", automation, s.track(), 0, 960).ok());
            expect(s.run("channel.remove", makeArgs({ { "channel", channel } })).ok());
            expect(s.project().patterns[0].notes.empty() && s.project().automations.empty() && s.project().clips->empty());

            const auto insert = s.project().mixer[1].id;
            expect(s.run("mixer.remove", makeArgs({ { "track", insert } })).ok());
            expectEquals(s.project().channels[0].mixerTrack, s.project().master().id);
            expect(! s.run("mixer.remove", makeArgs({ { "track", s.project().master().id } })).ok());
            expect(! s.run("pattern.remove", makeArgs({ { "pattern", s.pattern() } })).ok(), "last pattern");
        }

        beginTest("Mixer routing refuses feedback");
        {
            test::Session s;
            const auto a = s.project().mixer[1].id, b = s.project().mixer[2].id;
            expect(s.run("mixer.set", makeArgs({ { "track", a }, { "output", b } })).ok());
            expect(! s.run("mixer.set", makeArgs({ { "track", b }, { "output", a } })).ok());
            expect(! s.run("mixer.set", makeArgs({ { "track", b }, { "output", b } })).ok());
        }

        beginTest("Sends: change, refuse feedback, disappear with their target");
        {
            test::Session s;
            const auto a = s.project().mixer[1].id, b = s.project().mixer[2].id;
            const auto send = [&](Id from, Id to, double amount) { return s.run("mixer.send", makeArgs({ { "track", from }, { "target", to }, { "amount", amount } })); };
            expect(send(a, b, 0.5).ok() && send(a, b, 0.25).ok());
            expectEquals((int) s.project().mixer[1].sends.size(), 1);
            expectEquals(s.project().mixer[1].sends[0].amount, 0.25f);
            expect(! send(b, a, 0.5).ok(), "a loop through a send");
            expect(! s.run("mixer.set", makeArgs({ { "track", b }, { "output", a } })).ok(), "a loop through an output");
            expect(! send(a, a, 0.5).ok());
            expect(! send(s.project().master().id, a, 0.5).ok());
            Project loaded;
            expect(ProjectSerializer::fromJson(ProjectSerializer::toJson(s.project()), loaded).wasOk() && loaded == s.project());
            s.run("mixer.remove", makeArgs({ { "track", b } }));
            expect(s.project().mixer[1].sends.empty());
            s.store.undo();
            s.run("mixer.send", makeArgs({ { "track", a }, { "target", b }, { "remove", true } }));
            expect(s.project().mixer[1].sends.empty());
        }

        beginTest("Splitting a clip keeps its content aligned");
        {
            test::Session s;
            const auto id = (int) s.addClip("pattern", s.pattern(), s.track(), 960, 3840).output["ids"][0];
            expect(s.run("clip.split", makeArgs({ { "clip", id }, { "at", 1920 } })).ok());
            const auto& clips = *s.project().clips;
            expect(clips.size() == 2 && clips[0].length == 960 && clips[1].start == 1920 && clips[1].length == 2880 && clips[1].offset == 960);
            expect(! s.run("clip.split", makeArgs({ { "clip", id }, { "at", 960 } })).ok());
        }

        beginTest("Markers stay in order and survive a file");
        {
            test::Session s;
            const auto late = s.run("marker.add", makeArgs({ { "tick", 7680 }, { "name", "Chorus" } })).id();
            const auto early = s.run("marker.add", makeArgs({ { "tick", 0 }, { "name", "Intro" } })).id();
            expect(s.project().markers.front().id == early);
            expect(s.run("marker.set", makeArgs({ { "marker", early }, { "tick", 15360 } })).ok() && s.project().markers.front().id == late);
            auto copy = s.project();
            expect(ProjectSerializer::fromVar(ProjectSerializer::toVar(s.project()), copy).wasOk() && copy == s.project());
            expect(s.run("marker.remove", makeArgs({ { "marker", late } })).ok() && s.project().markers.size() == 1);
            expect(! s.run("marker.set", makeArgs({ { "marker", late } })).ok());
        }

        beginTest("Notes are transformed as a group");
        {
            test::Session s;
            const auto channel = s.run("channel.add", makeArgs({ { "instrument", "synth" } })).id();
            const auto pattern = s.pattern();
            const auto fill = [&](std::initializer_list<std::array<int, 3>> list) {
                s.run("notes.remove", makeArgs({ { "pattern", pattern }, { "channel", channel } }));
                juce::Array<juce::var> notes;
                for (const auto& [start, length, key] : list)
                    notes.add(makeArgs({ { "start", start }, { "length", length }, { "key", key } }));
                return s.run("notes.add", makeArgs({ { "pattern", pattern }, { "channel", channel }, { "notes", notes } })).output["ids"];
            };
            const auto transform = [&](const char* action, juce::var ids = {}, double amount = 0.5) {
                auto args = makeArgs({ { "pattern", pattern }, { "channel", channel }, { "action", action }, { "grid", 240 }, { "amount", amount }, { "seed", 7 } });
                if (! ids.isVoid())
                    args.getDynamicObject()->setProperty("ids", ids);
                return s.run("notes.transform", args);
            };
            const auto shape = [&] { // "start+length:key", in order
                juce::StringArray text;
                for (const auto& n : s.project().findPattern(pattern)->notesFor(channel))
                    text.add(juce::String(n.start) + "+" + juce::String(n.length) + ":" + juce::String(n.key));
                return text.joinIntoString(" ");
            };
            fill({ { 0, 100, 60 }, { 480, 100, 62 }, { 960, 100, 64 } });
            expect(transform("legato").ok());
            expectEquals(shape(), juce::String("0+480:60 480+480:62 960+100:64"));
            transform("reverse");
            expectEquals(shape(), juce::String("0+100:64 100+480:62 580+480:60"));

            fill({ { 0, 960, 60 }, { 0, 960, 64 }, { 0, 960, 67 }, { 960, 480, 72 } });
            const auto ids = transform("arpeggiate").output["ids"];
            expectEquals(shape(), juce::String("0+240:60 240+240:64 480+240:67 720+240:60 960+480:72"));
            std::set<Id> unique;
            for (const auto& n : s.project().findPattern(pattern)->notesFor(channel))
                unique.insert(n.id);
            expect(unique.size() == 5 && ! unique.contains(0) && ids.size() == 5);

            fill({ { 0, 600, 60 } });
            transform("chop");
            expectEquals(shape(), juce::String("0+240:60 240+240:60 480+120:60"));

            fill({ { 0, 960, 60 }, { 0, 960, 64 }, { 0, 960, 67 } });
            transform("strum");
            expectEquals(shape(), juce::String("0+960:60 24+936:64 48+912:67"));

            const auto two = fill({ { 480, 240, 60 }, { 960, 240, 62 } });
            transform("humanizeTiming", juce::Array<juce::var> { two[1] }, 1.0);
            auto notes = s.project().findPattern(pattern)->notesFor(channel);
            expect(notes[0].start == 480 && notes[1].start != 960 && std::abs(notes[1].start - 960) <= 48, "only the chosen note moves");
            transform("humanizeVelocity", {}, 1.0);
            notes = s.project().findPattern(pattern)->notesFor(channel);
            expect(notes[0].velocity != 0.8f && notes[0].velocity <= 1.0f);
            fill({});
            expect(! transform("legato").ok(), "nothing to change");
        }

        beginTest("Moving tracks, patterns and effects");
        {
            test::Session s;
            const auto at = [](const auto& list, Id id) { return (int) (findById(list, id) - list.data()); };
            const auto track = s.project().tracks[2].id, insert = s.project().mixer[2].id, master = s.project().master().id;
            const auto pattern = s.run("pattern.add", {}).id();
            const auto run = [&](const char* name, std::initializer_list<std::pair<const char*, juce::var>> args) {
                auto* o = new juce::DynamicObject();
                for (const auto& [key, value] : args)
                    o->setProperty(key, value);
                return s.run(name, juce::var(o));
            };
            expect(run("track.move", { { "track", track }, { "index", 0 } }).ok() && at(s.project().tracks, track) == 0);
            expect(run("track.move", { { "track", track }, { "index", 9999 } }).ok() && s.project().tracks.back().id == track);
            const auto added = run("track.add", { { "index", 1 } }).id();
            expectEquals(at(s.project().tracks, added), 1);
            expect(run("pattern.move", { { "pattern", pattern }, { "index", 0 } }).ok() && s.project().patterns.front().id == pattern);
            expect(run("mixer.move", { { "track", insert }, { "index", 1 } }).ok() && at(s.project().mixer, insert) == 1);
            expect(! run("mixer.move", { { "track", insert }, { "index", 0 } }).ok() && ! run("mixer.move", { { "track", master }, { "index", 2 } }).ok() && s.project().master().id == master, "the master stays first");

            const auto a = s.project().mixer[1].id, b = s.project().mixer[2].id, c = s.project().mixer[3].id;
            const auto effect = run("effect.add", { { "track", a }, { "type", "compressor" }, { "params", makeArgs({ { "ratio", 7 } }) } }).id();
            const auto delay = run("effect.add", { { "track", b }, { "type", "delay" } }).id();
            run("automation.add", { { "target", effect }, { "param", "threshold" } });
            const auto curves = s.project().automations.size();
            expect(run("effect.move", { { "device", effect }, { "track", b }, { "index", 0 } }).ok());
            expect(s.project().mixer[1].effects.empty() && s.project().mixer[2].effects[0].id == effect && s.project().mixer[2].effects[1].id == delay);
            expect(s.project().automations.size() == curves, "the automation follows");
            expect(run("effect.move", { { "device", effect } }).ok() && s.project().mixer[2].effects[1].id == effect, "to the end when no place is given");
            const auto copy = run("effect.duplicate", { { "device", effect }, { "track", a } }).id();
            expect(copy != effect && s.project().mixer[1].effects.size() == 1 && s.project().findDevice(copy)->params == s.project().findDevice(effect)->params);

            // A compressor that listens to a track cannot go where that track gets its sound from
            run("mixer.set", { { "track", c }, { "output", b } });
            expect(run("device.set", { { "device", copy }, { "sidechain", b } }).ok());
            expect(! run("effect.move", { { "device", copy }, { "track", c } }).ok() && ! run("effect.duplicate", { { "device", copy }, { "track", c } }).ok());
            expect(s.project().mixer[1].effects.size() == 1, "a refused move changes nothing");
            expect(run("effect.move", { { "device", copy }, { "track", b } }).ok() && s.project().findDevice(copy)->sidechain == 0, "on the track it listened to, it hears that anyway");
            for (int i = 0; i < 20; ++i)
                s.run("effect.duplicate", makeArgs({ { "device", delay } }));
            expectEquals((int) s.project().findMixerTrack(b)->effects.size(), maxEffects);
        }

        beginTest("Removing a sample removes its clips and frees channels");
        {
            test::Session s;
            const auto channel = s.run("channel.add", makeArgs({ { "instrument", "sampler" }, { "sample", "C:/a.wav" } })).id();
            const auto sample = s.project().findChannel(channel)->sample;
            s.addClip("audio", sample, s.track(), 0, 960);
            expect(s.run("sample.set", makeArgs({ { "sample", sample }, { "name", "Loop" } })).ok() && s.project().findSample(sample)->name == "Loop");
            const auto clips = s.project().clips->size();
            expect(s.run("sample.remove", makeArgs({ { "sample", sample } })).ok());
            expect(s.project().findSample(sample) == nullptr && s.project().findChannel(channel)->sample == 0 && s.project().clips->size() == clips - 1);
            expect(! s.run("sample.remove", makeArgs({ { "sample", sample } })).ok());
        }

        beginTest("Scripts resolve names and apply all or nothing");
        {
            test::Session s;
            const auto before = s.project();
            const auto good = juce::JSON::parse(R"([
                { "command": "channel.add", "args": { "instrument": "synth", "name": "Lead" }, "as": "lead" },
                { "command": "device.set", "args": { "device": "$lead.device", "params": { "osc1Wave": "Square" } } },
                { "command": "notes.add", "args": { "pattern": "$pattern", "channel": "$lead", "notes": [ { "start": 0, "key": 72 } ] } }
            ])");
            const auto outcome = CommandScript::run(s.store, good, "Generate");
            expect(outcome.status.wasOk(), outcome.status.getErrorMessage());
            expectEquals(s.project().channels.back().instrument.params[synth::osc1Wave], 3.0f);
            expect(s.store.undo());
            expect(s.project().channels.size() == before.channels.size());

            const auto bad = juce::JSON::parse(R"([
                { "command": "pattern.add", "args": { "name": "A" } },
                { "command": "notes.add", "args": { "pattern": "$nowhere", "channel": 1, "notes": [] } } ])");
            const auto failed = CommandScript::run(s.store, bad, "Generate");
            expect(failed.status.failed());
            expect(failed.status.getErrorMessage().contains("Command 2"), failed.status.getErrorMessage());
            expect(s.project().patterns.size() == 1);
        }

        testNotation();
        testBatches();
        testNames();
    }

    void testNotation() {
        beginTest("Notes written as text");
        {
            Notation::Writer w;
            const auto result = w.readNotes("D5:4 F#5@0.5 r:8 | Bb3+D4+F4:16! | C5:4/3 C5 C5 Cb5:0.5~ r:11.5");
            expect(result.wasOk(), result.getErrorMessage());
            expectEquals((int) w.notes.size(), 9);
            const auto is = [&](size_t i, int start, int length, int key, float velocity) {
                const auto& n = w.notes[i];
                expect(n.start == start && n.length == length && n.key == key && std::abs(n.velocity - velocity) < 0.001f, "note " + juce::String((int) i));
            };
            is(0, 0, 960, 62, 0.8f);
            is(1, 960, 960, 66, 0.5f); // keeps the length, but not the velocity
            is(2, 3840, 3840, 46, 1.0f);
            is(3, 3840, 3840, 50, 1.0f);
            is(6, 8000, 320, 60, 0.8f); // triplets fill the beat exactly
            is(7, 8320, 320, 60, 0.8f);
            is(8, 8640, 120 + 60, 59, 0.8f); // the slide reaches into the next note
            expectEquals(w.position, 3.0 * 3840);
        }
        beginTest("Steps written as text");
        {
            Notation::Writer w;
            w.key = 42;
            const auto result = w.readSteps("x.Xo ...3 .... .... | 4");
            expect(result.wasOk(), result.getErrorMessage());
            expectEquals((int) w.notes.size(), 10);
            expect(w.notes[1].start == 480 && w.notes[1].velocity == 1.0f && w.notes[2].velocity == 0.4f && w.notes[0].key == 42);
            expect(w.notes[3].start == 1680 && w.notes[4].start == 1760 && w.notes[5].start == 1840 && w.notes[5].length == 80, "a roll");
            expect(w.notes.back().start == 3840 + 180);
        }
        beginTest("Mistakes in notation are explained");
        {
            const auto problem = [](const char* notes, const char* steps = nullptr) {
                Notation::Writer w;
                return (steps != nullptr ? w.readSteps(steps) : w.readNotes(notes)).getErrorMessage();
            };
            expect(problem("D5:16 | H5").contains("bar 2") && problem("D5:16 | H5").contains("H5"));
            expect(problem("D5:15 | D5").contains("15 of 16"), problem("D5:15 | D5"));
            for (const auto* wrong : { "D", "D5:", "D5:0", "D5:x", "D5@2", "D5@", "D5:1/0", "D5:4/", "+", "D5+", "D55", "G#10", "5", "d5", "D5:2000", "D5:-1", ":4", "@0.5", "~", "D5:1.2.3", "D5:1024 D5" })
                expect(problem(wrong).isNotEmpty(), wrong);
            expect(problem("", "x..y").contains("'y'") && problem("", "x... |").isNotEmpty() && problem("", "1").isNotEmpty());
            expect(problem("").isEmpty() && problem("", "").isEmpty(), "nothing is not a mistake");
            expect(Notation::keyFromName("C0") == 0 && Notation::keyFromName("G10") == 127 && Notation::keyFromName("Cb5") == 59 && Notation::keyFromName("Cb0") == -1);
            std::vector<Notation::BarRange> bars;
            expect(Notation::readBars("1-8 17, 21-24", bars).wasOk() && bars.size() == 3 && bars[0].count == 8 && bars[1].first == 16 && bars[1].count == 1);
            for (const auto* wrong : { "", "0", "0-3", "4-2", "a", "1-", "-2", "1-2-3", "1.5", "999999" })
                expect(Notation::readBars(wrong, bars).failed(), wrong);
            std::vector<Notation::CurvePoint> curve;
            expect(Notation::readCurve("1:300 9.5:-6^-0.4", curve).wasOk() && curve[1].bar == 8.5 && curve[1].value == -6.0f && curve[1].bend == -0.4f);
            for (const auto* wrong : { "", "0:1", "1", "1:", "1:2^3", "1:2^", "x:1", "3:1 2:1" })
                expect(Notation::readCurve(wrong, curve).failed(), wrong);
        }
    }

    void testBatches() {
        beginTest("Writing a pattern fills, replaces and measures");
        {
            test::Session s;
            const auto part = [](Id channel, const char* kind, const juce::String& text) { return makeArgs({ { "channel", channel }, { kind, text } }); };
            const auto write = [&](juce::var args, juce::Array<juce::var> parts) {
                args.getDynamicObject()->setProperty("parts", parts);
                return s.run("pattern.write", args);
            };
            const auto notes = [&](Id pattern, int channel) { return s.project().findPattern(pattern)->notesFor(s.channel(channel)); };
            const auto made = write(makeArgs({ { "name", "Beat" } }), { part(s.channel(0), "steps", "x...x...x...x...|x"), part(s.channel(4), "notes", "D5:4"), part(s.channel(4), "notes", "A4:2 A4") });
            expect(made.ok(), made.error());
            expect(s.project().findPattern(made.id())->steps == 32 && s.project().findPattern(made.id())->name == "Beat", "whole bars");
            expect(notes(made.id(), 0).size() == 5 && notes(made.id(), 4).size() == 3, "two parts for one channel add up");
            expectEquals((int) made.output["notes"], 8);
            expect(s.store.undo() && s.project().findPattern(made.id()) == nullptr && s.store.redo());

            const auto over = write(makeArgs({ { "pattern", made.id() } }), { part(s.channel(0), "steps", "X...") });
            expect(over.ok() && over.id() == made.id() && notes(made.id(), 0).size() == 1 && notes(made.id(), 4).size() == 3, "only the channels that are named are replaced");
            expect(write(makeArgs({ { "pattern", made.id() }, { "keep", true } }), { part(s.channel(0), "steps", "..x.") }).ok() && notes(made.id(), 0).size() == 2);

            const auto before = s.project();
            const auto tooLong = write(makeArgs({ { "bars", 1 } }), { part(s.channel(1), "steps", "x..."), part(s.channel(0), "steps", "x...x...x...x...x") });
            expect(! tooLong.ok() && tooLong.error().contains("Part 2") && tooLong.error().contains("17"), tooLong.error());
            expect(! write(makeArgs({}), { part(999, "steps", "x") }).ok() && ! write(makeArgs({}), { makeArgs({ { "channel", s.channel(0) } }) }).ok());
            expect(! write(makeArgs({ { "pattern", 999 } }), { part(s.channel(0), "steps", "x") }).ok() && ! write(makeArgs({ { "bars", 65 } }), {}).ok());
            expect(s.project() == before, "a failure changes nothing");

            const auto more = write(makeArgs({}), { makeArgs({ { "channel", s.channel(4) }, { "notes", "C5:4 E5" }, { "repeat", 3 }, { "at", 2.5 }, { "transpose", -12 }, { "velocity", 0.5 } }) });
            const auto list = notes(more.id(), 4);
            expect(list.size() == 6 && list[0].start == 600 && list[0].key == 48 && list[0].velocity == 0.5f && list[5].start == 600 + 5 * 960, "repeat, at and transpose");
            const auto late = write(makeArgs({ { "bars", 2 } }), { makeArgs({ { "channel", s.channel(0) }, { "steps", "x...............|x..............." }, { "at", 0.06 } }) });
            expect(late.ok() && notes(late.id(), 0)[1].start == 3840 + 14, "slightly late, but the bars still add up: " + late.error());
            const auto human = [&](float amount) { return notes(write(makeArgs({ { "pattern", more.id() } }), { makeArgs({ { "channel", s.channel(4) }, { "steps", "x.x.x.x." }, { "humanize", amount } }) }).id(), 4); };
            const auto stiff = human(0.0f), loose = human(0.5f), again = human(0.5f);
            bool moved = false, same = true;
            for (size_t i = 0; i < stiff.size(); ++i) {
                moved |= stiff[i].start != loose[i].start || stiff[i].velocity != loose[i].velocity;
                same &= loose[i].start == again[i].start && loose[i].velocity == again[i].velocity;
                expect(std::abs(stiff[i].start - loose[i].start) <= 24);
            }
            expect(moved && same, "varied, but repeatable");
        }

        beginTest("Arranging, automating and mixing in one call");
        {
            test::Session s;
            s.addNote(s.pattern(), s.channel(0), 0);
            const auto placed = s.run("clips.place", makeArgs({ { "rows", juce::Array<juce::var> { makeArgs({ { "source", s.pattern() }, { "track", s.track(1) }, { "bars", "1-4 9" } }) } } }));
            expect(placed.ok() && placed.output["ids"].size() == 2, placed.error());
            const auto& clips = *s.project().clips;
            expect(clips[0].start == 0 && clips[0].length == 4 * 3840 && clips[1].start == 8 * 3840 && clips[1].length == 3840 && clips[1].track == s.track(1));
            expect(! s.run("clips.place", makeArgs({ { "rows", juce::Array<juce::var> { makeArgs({ { "source", s.track(0) }, { "track", s.track(1) }, { "bars", "1" } }) } } })).ok());

            const auto device = s.project().channels[4].instrument.id;
            const auto sweep = s.run("automation.write", makeArgs({ { "target", device }, { "param", "cutoff" }, { "track", s.track(2) }, { "curve", "2:200 4:2000^0.5" } }));
            expect(sweep.ok(), sweep.error());
            const auto* automation = s.project().findAutomation(sweep.id());
            const auto* clip = s.project().findClip((int) sweep.output["clip"]);
            expect(clip->start == 3840 && clip->length == 7680 && automation->points->at(1).tick == 7680);
            const auto* spec = s.project().findParam(device, "cutoff");
            expectWithinAbsoluteError(spec->denormalise(automation->valueAt(0)), 200.0f, 1.0f);
            expectWithinAbsoluteError(spec->denormalise(automation->valueAt(7680)), 2000.0f, 5.0f);
            expect(! s.run("automation.write", makeArgs({ { "target", device }, { "param", "cutoff" }, { "track", s.track(2) }, { "curve", "1:5" } })).ok(), "outside the range");

            const auto tracks = s.project().mixer.size();
            const auto bus = s.run("mixer.add", makeArgs({ { "name", "Bus" }, { "volume", 0.5 }, { "effects", juce::Array<juce::var> { makeArgs({ { "type", "eq" } }), makeArgs({ { "type", "limiter" }, { "params", makeArgs({ { "gain", 3 } }) } }) } } }));
            expect(bus.ok(), bus.error());
            const auto* t = s.project().findMixerTrack(bus.id());
            expect(t->effects.size() == 2 && t->effects[1].id == (int) bus.output["effect2"] && t->effects[1].params[limiter::gain] == 3.0f && t->volume == 0.5f);
            expect(s.run("mixer.add", makeArgs({ { "output", bus.id() } })).ok() && s.project().mixer.back().output == bus.id());
            expect(! s.run("mixer.add", makeArgs({ { "effects", juce::Array<juce::var> { makeArgs({ { "type", "eq" }, { "params", makeArgs({ { "gain", 3 } }) } }) } } })).ok() && s.project().mixer.size() == tracks + 2);

            const auto marker = s.run("marker.add", makeArgs({ { "bar", 9 }, { "name", "Chorus" } }));
            expect(marker.ok() && s.project().markers.back().tick == 8 * 3840 && ! s.run("marker.add", makeArgs({ { "name", "Nowhere" } })).ok());
            expect(s.run("project.set", makeArgs({ { "key", "Eb" }, { "scale", "Phrygian dominant" } })).ok() && s.project().key == 3 && s.project().scale == "Phrygian dominant");
            expect(! s.run("project.set", makeArgs({ { "key", "H" } })).ok() && ! s.run("project.set", makeArgs({ { "scale", "Loud" } })).ok());
            expect(s.run("project.set", makeArgs({ { "scale", "None" } })).ok() && s.project().scale.isEmpty());
        }
    }

    void testNames() {
        beginTest("Scripts find what is there by name");
        {
            test::Session s;
            const auto run = [&](const char* text) { return CommandScript::run(s.store, juce::JSON::parse(text), "Edit", {}, juce::File("C:/Songs")); };
            const auto outcome = run(R"([
                ["channel.set", { "channel": "$channel:Kick", "volume": 0.5 }],
                ["device.set", { "device": "$channel:Aqua Synth.device", "params": "$preset:Dew Pluck" }],
                ["effect.add", { "track": "$mixer:Insert 2", "type": "limiter" }],
                ["device.set", { "device": "$mixer:Insert 2.effect1", "params": { "gain": 5 } }],
                ["pattern.write", { "pattern": "$pattern:Pattern 1", "parts": [{ "channel": "$channel:Hat", "steps": "x" }] }, "p"],
                ["clips.place", { "rows": [{ "source": "$p", "track": "$track:Track 3", "bars": "1" }] }],
                ["sample.add", { "path": "samples/oud.wav" }],
                ["sample.add", { "path": "factory:Drums/Rim.wav" }] ])");
            expect(outcome.status.wasOk(), outcome.status.getErrorMessage());
            expect(s.project().channels[0].volume == 0.5f && s.project().channels[4].instrument.params[synth::sustain] == 0.0f);
            expect(s.project().mixer[2].effects[0].params[limiter::gain] == 5.0f && s.project().clips->size() == 1);
            const auto& samples = s.project().samples;
            expect(samples.back().path == "factory:Drums/Rim.wav" && samples[samples.size() - 2].path.replaceCharacter('\\', '/') == "C:/Songs/samples/oud.wav", samples[samples.size() - 2].path);

            const auto before = s.project();
            const auto problem = [&](const char* text) { const auto o = run(text); expect(o.status.failed() && s.project() == before, text); return o.status.getErrorMessage(); };
            expect(problem(R"([["channel.set", { "channel": "$channel:Kik" }]])").contains("Kick"), "says what there is");
            problem(R"([["pattern.add", {}], ["device.set", { "device": "$mixer:Insert 2.effect2" }]])");
            problem(R"([["pattern.add", {}], ["pattern.add", {}, 3]])");
            problem(R"([["pattern.add", {}], { "command": "pattern.add", "arguments": {} }])");
            problem(R"([["pattern.add", {}], 5])");
            problem(R"([["pattern.add", {}], ["channel.set", { "channel": "$preset:Nothing" }]])");
            s.run("pattern.add", makeArgs({ { "name", "Pattern 1" } }));
            expect(run(R"([["pattern.remove", { "pattern": "$pattern:Pattern 1" }]])").status.getErrorMessage().contains("2 patterns"), "an ambiguous name is refused");
        }

        beginTest("The short description is complete");
        {
            const auto text = Describe::brief();
            for (const auto& c : CommandRegistry::instance().all())
                expect(text.contains(c.name + " "), c.name);
            for (const auto& d : deviceTypes())
                expect(text.contains(d.id + " ("), d.id);
            expect(text.contains("Kick Deep") && text.contains("Dew Pluck") && text.contains("Phrygian dominant"));
            expect(text.length() * 4 < juce::JSON::toString(CommandRegistry::instance().describe()).length());
            juce::String some;
            expect(Describe::details({ "pattern.write", "synth", "Dew Pluck" }, some).wasOk() && some.contains("humanize") && some.contains("cutoff"));
            expect(Describe::details({ "nothing" }, some).failed());
        }
    }
};
static CommandTests commandTests;
