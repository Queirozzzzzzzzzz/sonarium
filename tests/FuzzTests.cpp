#include "TestSupport.h"

#include "audio/Engine.h"

#include <map>

using namespace sonarium;
using juce::var;

/** Random commands and random damage. Every step is repeatable from its seed.

    Longer runs: set SONARIUM_FUZZ to "<steps> <first seed> <number of seeds>". */
struct FuzzTests : juce::UnitTest {
    FuzzTests() : UnitTest("Fuzz", "Fuzz") {}

    struct Generator {
        juce::Random random;
        const Project& project;

        int below(int n) { return random.nextInt(std::max(1, n)); }
        bool chance(float p) { return random.nextFloat() < p; }

        template <typename List> Id anyOf(const List& list) { return list.empty() ? 0 : list[(size_t) below((int) list.size())].id; }

        Id device() {
            const int n = below((int) (project.channels.size() + project.mixer.size()));
            if (n < (int) project.channels.size())
                return project.channels[(size_t) n].instrument.id;
            const auto& effects = project.mixer[(size_t) n - project.channels.size()].effects;
            return effects.empty() ? device0() : anyOf(effects);
        }
        Id device0() { return project.channels.empty() ? 0 : project.channels.front().instrument.id; }

        Id noteId() {
            const auto& pattern = project.patterns[(size_t) below((int) project.patterns.size())];
            for (const auto& part : pattern.notes)
                if (! part.second->empty() && chance(0.6f))
                    return anyOf(*part.second);
            return 0;
        }

        Id idFor(const juce::String& command, const juce::String& name) {
            if (chance(0.04f))
                return below(project.nextId + 5) - 2; // of another kind, or none at all
            if (name == "channel") return anyOf(project.channels);
            if (name == "pattern") return anyOf(project.patterns);
            if (name == "sample") return anyOf(project.samples);
            if (name == "marker") return anyOf(project.markers);
            if (name == "automation") return anyOf(project.automations);
            if (name == "clip") return anyOf(*project.clips);
            if (name == "device") return device();
            if (name == "mixerTrack" || name == "output" || name == "sidechain") return chance(0.2f) ? 0 : anyOf(project.mixer);
            if (name == "track") return command.startsWith("mixer.") || command.startsWith("effect.") ? anyOf(project.mixer) : anyOf(project.tracks);
            if (name == "target" && command == "mixer.send") return anyOf(project.mixer);
            if (name == "target") return chance(0.1f) ? 0 : chance(0.4f) ? anyOf(project.channels) : chance(0.4f) ? anyOf(project.mixer) : device();
            if (name == "source") return chance(0.6f) ? anyOf(project.patterns) : chance(0.5f) ? anyOf(project.samples) : anyOf(project.automations);
            if (name == "vocal") return anyOf(project.vocals);
            if (name == "phrase") return phrase();
            if (name == "id") return command.startsWith("clips") ? anyOf(*project.clips) : noteId();
            return 0;
        }

        Id phrase() {
            const auto* v = project.findVocal(anyOf(project.vocals));
            return v == nullptr ? 0 : anyOf(*v->phrases);
        }

        double number(const Param& p) {
            const double low = p.max > p.min ? p.min : -10.0, high = p.max > p.min ? p.max : 10.0;
            if (chance(0.02f)) return high + 1.0;
            if (chance(0.08f)) return low;
            if (chance(0.08f)) return high;
            if (high - low > 100000.0) // ticks: mostly near the start and on the grid
                return low + (chance(0.8f) ? below(64) * 240 : chance(0.9f) ? below(20000) : below((int) (high - low)));
            return low + random.nextDouble() * (high - low);
        }

        var deviceParams() {
            const auto* device = project.findDevice(this->device());
            const auto* type = device != nullptr ? findDeviceType(device->type) : nullptr;
            auto* object = new juce::DynamicObject();
            if (type != nullptr && ! type->params.empty())
                for (int i = below(4); i >= 0; --i) {
                    const auto& p = type->params[(size_t) below((int) type->params.size())];
                    object->setProperty(p.id, p.denormalise(random.nextFloat()));
                }
            return object;
        }

        juce::String text(const Param& p) {
            if (! p.choices.isEmpty())
                return p.choices[below(p.choices.size())];
            if (p.name == "param") {
                static const juce::StringArray names { "volume", "pan", "bpm", "cutoff", "gain", "mix", "threshold", "plugin:7", "nothing" };
                return chance(0.2f) ? sendParam(anyOf(project.mixer)) : names[below(names.size())];
            }
            if (p.name == "notes" || p.name == "steps" || p.name == "bars" || p.name == "curve" || p.name == "pitch") {
                static const std::map<juce::String, juce::StringArray> words {
                    { "notes", { "D5:4", "F#4", "Bb3:2/3", "r:2", "C4+E4+G4:8@0.4", "A3~", "G5:0.25!", "|", "C0:16", "H5", "D5:0", "B10" } }, { "steps", { "x...", "X.o.", "x3.9", "....", "|", "q" } },
                    { "bars", { "1-8", "3", "12-14", "0", "5-2", "99999-99999" } }, { "curve", { "1:0", "2.5:0.5^0.3", "9:1", "9:-1", "x" } }, { "pitch", { "C5", "F#3", "nothing" } } };
                const auto& list = words.at(p.name);
                juce::StringArray chosen;
                for (int i = p.name == "pitch" ? 0 : below(5); i >= 0; --i)
                    chosen.add(list[chance(0.03f) ? below(list.size()) : below(p.name == "notes" ? 7 : p.name == "steps" ? 4 : p.name == "pitch" ? 2 : 3)]);
                return chosen.joinIntoString(" ");
            }
            if (p.name == "voice")
                return chance(0.9f) ? "am_puck" : "nobody";
            if (p.name == "pronounce")
                return chance(0.7f) ? juce::String() : chance(0.5f) ? "legacy = L EH1 G AH0 S IY0" : "legacy = X";
            if (p.name == "text") { // lyrics
                static const juce::StringArray lines { "one two", "le-ga-cy", "red,", "fire a-gain", "- -- -", "[00:12.50]one\n[00:14]two three", "[ar:x]\nxqzv 42" };
                return lines[below(lines.size())];
            }
            if (p.name == "path" || p.name == "sample")
                return chance(0.8f) ? "factory:Drums/Sound " + juce::String(below(6)) + ".wav" : "C:/none/" + juce::String(below(4)) + ".wav";
            static const juce::StringArray texts { "", "A", "Loud \"quoted\" {name}", juce::CharPointer_UTF8("S\xc3\xa3o \xe2\x99\xab"), "../..\\x", "  " };
            return texts[below(texts.size())];
        }

        var value(const juce::String& command, const Param& p) {
            if (chance(0.004f))
                return chance(0.5f) ? var("wrong") : var();
            switch (p.type) {
                case Param::Type::integer: return juce::roundToInt(number(p));
                case Param::Type::number: return number(p);
                case Param::Type::boolean: return chance(0.5f);
                case Param::Type::string: return text(p);
                case Param::Type::colour: return colourToText((juce::uint32) random.nextInt());
                case Param::Type::id: return idFor(command, p.name);
                case Param::Type::object: return deviceParams();
                case Param::Type::list: break;
            }
            juce::Array<var> list;
            for (int i = below(p.name == "points" ? 9 : 5); i >= 0; --i)
                list.add(p.items.empty() ? var(command.startsWith("clips") ? anyOf(*project.clips) : command.startsWith("vocal") ? phrase() : noteId()) : arguments(command, p.items));
            return list;
        }

        var arguments(const juce::String& command, const std::vector<Param>& params) {
            auto* object = new juce::DynamicObject();
            for (const auto& p : params)
                if (chance(p.required ? 0.995f : 0.35f))
                    object->setProperty(p.name, value(command, p));
            return object;
        }
    };

    /** Reading repairs whatever is wrong, so a project that survives unchanged was right. */
    void expectSound(const Project& p, const juce::String& context) {
        Project copy;
        const auto result = ProjectSerializer::fromVar(ProjectSerializer::toVar(p), copy);
        expect(result.wasOk(), context + ": " + result.getErrorMessage());
        if (copy != p) {
            const auto wanted = juce::StringArray::fromLines(juce::JSON::toString(ProjectSerializer::toVar(p)));
            const auto got = juce::StringArray::fromLines(juce::JSON::toString(ProjectSerializer::toVar(copy)));
            int line = 0;
            while (line < std::min(wanted.size(), got.size()) && wanted[line] == got[line])
                ++line;
            expect(false, context + ": the project needs repair at \"" + wanted[line].trim() + "\", expected \"" + got[line].trim() + "\"");
        }
    }

    void fuzzCommands(int seed, int steps) {
        auto sound = std::make_shared<SampleData>();
        sound->audio.setSize(2, 30000);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 30000; ++i)
                sound->audio.setSample(c, i, 0.5f * std::sin((float) i * 0.05f));
        sound->sampleRate = 44100.0;

        test::Session s;
        const auto engine = std::make_unique<Engine>([&](const juce::String& path, const SampleVariant&) { return path.startsWith("factory:") ? sound : SamplePtr(); });
        engine->prepare(48000.0);
        Generator g { juce::Random(seed), s.project() };
        const auto& commands = CommandRegistry::instance().all();
        const auto same = [](Project a, const Project& b) { a.nextId = b.nextId; return a == b; };
        juce::AudioBuffer<float> block(2, 700);
        block.clear();
        int accepted = 0, failuresBefore = failed;

        for (int step = 0; step < steps && failed == failuresBefore; ++step) {
            const auto& command = commands[(size_t) g.below((int) commands.size())];
            if (command.name.contains("remove") && g.chance(0.6f))
                continue; // or little would ever grow
            const auto args = g.arguments(command.name, command.params);
            const auto context = "seed " + juce::String(seed) + ", step " + juce::String(step) + ", " + command.name + " " + juce::JSON::toString(args, true);
            const auto before = s.project();
            const auto result = s.run(command.name, args);
            if (! result.ok()) {
                expect(s.project() == before, context + ": refused, but changed the project");
                expect(result.error().isNotEmpty(), context);
                continue;
            }
            ++accepted;
            const auto after = s.project();
            expectSound(after, context);
            if (after != before) {
                expect(s.store.undo() && same(s.project(), before), context + ": undo");
                expect(s.store.redo() && same(s.project(), after), context + ": redo");
            }
            if (step % 4 == 0) {
                PlaybackSettings playback;
                playback.songMode = g.chance(0.7f);
                playback.metronome = g.chance(0.3f);
                playback.pattern = g.anyOf(s.project().patterns);
                engine->setPlayback(playback);
                if (g.chance(0.2f)) engine->seek(g.chance(0.8f) ? g.below(20000) : g.below(1 << 28));
                if (g.chance(0.2f)) engine->isPlaying() ? engine->stop() : engine->play(g.below(3));
                if (g.chance(0.05f)) engine->panic();
                engine->setProject(s.project());
                for (int i = 0; i < 4; ++i) {
                    engine->process(block.getArrayOfWritePointers(), 2, 1 + g.below(700));
                    expect(isFinite(block, block.getNumSamples()), context + ": sound");
                }
                expect(engine->invalidBlocks() == 0, context + ": invalid sound inside the engine");
            }
        }
        expect(accepted > steps / 4, "most calls make sense: " + juce::String(accepted));
    }

    // UnitTest does not tell its own test how it goes, so failures are counted here.
    int failed = 0;
    void expect(bool ok, const juce::String& message = {}) {
        failed += ! ok;
        UnitTest::expect(ok, message);
    }

    /** Replaces, removes or repeats random values. */
    static void damage(var& value, juce::Random& random, float probability) {
        static const var strange[] { var(), var(-1), var(0), var(1.0e300), var(std::numeric_limits<double>::quiet_NaN()), var(2147483647), var("text"), var(true), var(juce::Array<var>()), var(new juce::DynamicObject()) };
        if (random.nextFloat() < probability) {
            value = strange[random.nextInt((int) std::size(strange))].clone();
            return;
        }
        if (auto* list = value.getArray()) {
            for (auto& v : *list)
                damage(v, random, probability);
            if (! list->isEmpty() && random.nextFloat() < probability * 4.0f)
                list->add(list->getReference(random.nextInt(list->size())).clone()); // the same ids twice
        } else if (auto* object = value.getDynamicObject()) {
            const auto copy = object->getProperties();
            for (const auto& p : copy) {
                if (p.name == juce::Identifier("format") || p.name == juce::Identifier("version"))
                    continue;
                auto v = p.value;
                damage(v, random, probability);
                object->setProperty(p.name, v);
                if (random.nextFloat() < probability)
                    object->removeProperty(p.name);
            }
        }
    }

    void runTest() override {
        const auto setting = juce::StringArray::fromTokens(juce::SystemStats::getEnvironmentVariable("SONARIUM_FUZZ", "1500 1 6"), false);
        const int steps = setting[0].getIntValue(), first = setting[1].getIntValue(), seeds = setting[2].getIntValue();

        beginTest("Random commands leave a sound project that can be undone and played");
        for (int seed = first; seed < first + seeds; ++seed)
            fuzzCommands(seed, steps);

        beginTest("Damaged files open repaired or are refused");
        {
            test::Session s;
            Generator g { juce::Random(99), s.project() };
            const auto& commands = CommandRegistry::instance().all();
            for (int i = 0; i < 600; ++i)
                if (const auto& c = commands[(size_t) g.below((int) commands.size())]; ! c.name.contains("remove"))
                    s.run(c.name, g.arguments(c.name, c.params));
            const auto whole = ProjectSerializer::toVar(s.project());
            int opened = 0;
            for (int i = 0; i < seeds * 50; ++i) {
                juce::Random random(first * 1000 + i);
                auto document = whole.clone();
                damage(document, random, i % 3 == 0 ? 0.05f : 0.004f);
                Project p;
                if (ProjectSerializer::fromVar(document, p).wasOk()) {
                    ++opened;
                    expectSound(p, "damaged file " + juce::String(i));
                }
            }
            expect(opened > 0);
        }
    }
};

static FuzzTests fuzzTests;
