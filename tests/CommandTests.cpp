#include "TestSupport.h"

#include "ai/CommandScript.h"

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
    }
};
static CommandTests commandTests;
