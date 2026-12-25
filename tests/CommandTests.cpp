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
