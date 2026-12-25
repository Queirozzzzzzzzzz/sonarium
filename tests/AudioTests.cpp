#include "TestSupport.h"

#include "ai/CommandScript.h"
#include "ai/ProjectReport.h"
#include "audio/AudioExport.h"
#include "audio/Slices.h"
#include "audio/instruments/Voices.h"

#include <cstdlib>
#include <new>

using namespace sonarium;

// Counts allocations made while a thread is marked as real-time.
static thread_local bool realtimeSection = false;
static std::atomic<int> realtimeAllocations { 0 };

void* operator new(std::size_t size) {
    if (realtimeSection)
        ++realtimeAllocations;
    if (auto* p = std::malloc(size == 0 ? 1 : size))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete(void* p) noexcept {
    if (realtimeSection && p != nullptr)
        ++realtimeAllocations;
    std::free(p);
}
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

namespace {

/** A sampler channel that plays a single-sample impulse: every note becomes one nonzero sample. */
struct ImpulseRig {
    test::Session session;
    SamplePtr impulse;
    // An engine is too large for the stack of a function that makes dozens of them.
    std::unique_ptr<Engine> owned = std::make_unique<Engine>([this](const juce::String&, const SampleVariant&) { return impulse; });
    Engine& engine = *owned;
    Id channel, pattern;

    explicit ImpulseRig(double sampleRate) {
        auto data = std::make_shared<SampleData>();
        data->audio.setSize(1, 8);
        data->audio.clear();
        data->audio.setSample(0, 0, 1.0f);
        data->sampleRate = sampleRate;
        impulse = data;
        channel = session.channel(0);
        pattern = session.pattern();
        session.run("channel.set", makeArgs({ { "channel", channel }, { "volume", 1.0 }, { "mixerTrack", session.project().master().id } }));
        engine.prepare(sampleRate);
    }

    void update(bool song = false) {
        engine.setProject(session.project());
        PlaybackSettings s;
        s.songMode = song;
        s.pattern = pattern;
        engine.setPlayback(s);
    }

    /** Renders with changing block sizes and returns the positions of all impulses. */
    std::vector<int> onsets(int total, juce::Random random = juce::Random(5)) {
        std::vector<int> found;
        juce::AudioBuffer<float> block(2, 1024);
        for (int done = 0; done < total;) {
            const int n = std::min(total - done, 1 + random.nextInt(1024));
            engine.process(block.getArrayOfWritePointers(), 2, n);
            for (int i = 0; i < n; ++i)
                if (std::abs(block.getSample(0, i)) > 1.0e-4f)
                    found.push_back(done + i);
            done += n;
        }
        return found;
    }
};

juce::String describe(const std::vector<int>& values) {
    juce::StringArray text;
    for (const auto v : values)
        text.add(juce::String(v));
    return text.joinIntoString(", ");
}

/** The level of one frequency, by correlation. */
float levelAt(const juce::AudioBuffer<float>& audio, int start, int count, double hz, double rate, int channel = 0) {
    double re = 0, im = 0;
    for (int i = 0; i < count; ++i) {
        const double phase = juce::MathConstants<double>::twoPi * hz * i / rate, window = 1.0 - std::cos(juce::MathConstants<double>::twoPi * i / count);
        re += window * audio.getSample(channel, start + i) * std::cos(phase);
        im += window * audio.getSample(channel, start + i) * std::sin(phase);
    }
    return (float) (2.0 * std::sqrt(re * re + im * im) / count);
}

} // namespace

struct EngineTests : juce::UnitTest {
    EngineTests() : UnitTest("Engine", "Engine") {}

    void expectOnsets(const std::vector<int>& actual, const std::vector<int>& expected, const juce::String& what = {}) {
        expect(actual == expected, what + " expected " + describe(expected) + " but got " + describe(actual));
    }

    void runTest() override {
        beginTest("Notes start on the exact sample and patterns loop without drift");
        for (const double rate : { 44100.0, 48000.0, 96000.0 }) {
            ImpulseRig rig(rate);
            rig.session.run("project.set", makeArgs({ { "bpm", 120.0 } }));
            for (const int step : { 0, 3, 7, 15 })
                rig.session.addNote(rig.pattern, rig.channel, step * ticksPerStep);
            rig.update();
            rig.engine.play();
            const int bar = (int) (rate * 2.0), step = bar / 16;
            std::vector<int> expected;
            for (int b = 0; b < 4; ++b)
                for (const int s : { 0, 3, 7, 15 })
                    expected.push_back(b * bar + (int) std::floor(s * bar / 16.0));
            juce::ignoreUnused(step);
            expectOnsets(rig.onsets(bar * 4), expected, juce::String(rate));
        }

        beginTest("Odd tempos stay within one sample after hundreds of loops");
        {
            ImpulseRig rig(44100.0);
            rig.session.run("project.set", makeArgs({ { "bpm", 173.37 } }));
            rig.session.addNote(rig.pattern, rig.channel, 0);
            rig.update();
            rig.engine.play();
            const double bar = 44100.0 * 60.0 / 173.37 * 4.0;
            const auto found = rig.onsets((int) (bar * 300.5));
            expectEquals((int) found.size(), 301);
            for (size_t i = 0; i < found.size(); ++i)
                expect(std::abs(found[i] - bar * (double) i) <= 1.01, "loop " + juce::String((int) i) + " off by " + juce::String(found[i] - bar * (double) i));
        }

        beginTest("Changing the tempo while playing neither drops nor repeats notes");
        {
            ImpulseRig rig(44100.0);
            for (int s = 0; s < 16; ++s)
                rig.session.addNote(rig.pattern, rig.channel, s * ticksPerStep);
            rig.update();
            rig.engine.play();
            juce::Random random(3);
            size_t count = 0;
            double ticks = 0;
            for (int i = 0; i < 400; ++i) {
                const double bpm = 60 + random.nextInt(200);
                rig.session.run("project.set", makeArgs({ { "bpm", bpm } }));
                rig.update();
                const int n = 200 + random.nextInt(3000);
                count += rig.onsets(n, juce::Random(i)).size();
                ticks += n * bpm * ticksPerBeat / (44100.0 * 60.0);
            }
            expectWithinAbsoluteError((double) count, std::ceil(ticks / ticksPerStep), 1.0);
        }

        beginTest("Song mode plays clips with offset, trimming, repetition and loop region");
        {
            ImpulseRig rig(48000.0); // 25 samples per tick at 120 BPM
            rig.session.addNote(rig.pattern, rig.channel, 0);
            rig.session.addNote(rig.pattern, rig.channel, 1920);
            const auto clip = (int) rig.session.addClip("pattern", rig.pattern, rig.session.track(), 960, 3840 + 960).output["ids"][0];
            rig.update(true);
            rig.engine.play();
            expectOnsets(rig.onsets(7680 * 25), { 960 * 25, 2880 * 25, 4800 * 25 }, "repeat");

            rig.session.run("clips.set", makeArgs({ { "clips", juce::Array<juce::var> { makeArgs({ { "id", clip }, { "offset", 960 }, { "length", 1920 } }) } } }));
            rig.engine.stop();
            rig.onsets(64);
            rig.update(true);
            rig.engine.seek(0);
            rig.engine.play();
            expectOnsets(rig.onsets(3840 * 25), { 1920 * 25 }, "offset");

            rig.session.run("project.set", makeArgs({ { "loopEnabled", true }, { "loopStart", 1440 }, { "loopEnd", 2400 } }));
            rig.engine.stop();
            rig.onsets(64);
            rig.update(true);
            rig.engine.seek(1440);
            rig.engine.play();
            expectOnsets(rig.onsets(960 * 25 * 3), { 480 * 25, 1440 * 25, 2400 * 25 }, "loop region");
        }

        beginTest("Far too many notes at once never leave one hanging");
        {
            ImpulseRig rig(48000.0);
            auto& s = rig.session;
            s.run("pattern.set", makeArgs({ { "pattern", rig.pattern }, { "steps", 64 } }));
            for (int c = 0; c < 12; ++c) {
                const auto channel = s.run("channel.add", makeArgs({ { "instrument", "synth" } })).id();
                juce::Array<juce::var> notes;
                for (int k = 0; k < 300; ++k)
                    notes.add(makeArgs({ { "start", 0 }, { "length", k < 100 ? 480 : 1 }, { "key", 20 + k % 100 } }));
                s.run("notes.add", makeArgs({ { "pattern", rig.pattern }, { "channel", channel }, { "notes", notes } }));
            }
            rig.update();
            rig.engine.play();
            juce::AudioBuffer<float> block(2, 1000);
            float early = 0.0f, late = 0.0f;
            for (int i = 0; i < 240; ++i) { // five seconds; the notes last a quarter of one
                rig.engine.process(block.getArrayOfWritePointers(), 2, 1000);
                (i < 12 ? early : late) = block.getMagnitude(0, 1000);
            }
            expect(early > 0.1f && late == 0.0f, juce::String(early) + " " + juce::String(late));
        }

        beginTest("A tap shorter than a block sounds and ends");
        {
            ImpulseRig rig(48000.0);
            const auto synth = rig.session.run("channel.add", makeArgs({ { "instrument", "synth" } })).id();
            rig.update();
            juce::AudioBuffer<float> block(2, 1000);
            const auto play = [&](int blocks) {
                float peak = 0.0f;
                for (int i = 0; i < blocks; ++i) {
                    rig.engine.process(block.getArrayOfWritePointers(), 2, 1000);
                    peak = juce::jmax(peak, block.getMagnitude(0, 1000));
                }
                return peak;
            };
            play(1);
            for (int i = 0; i < 3; ++i) { // several taps on one key
                rig.engine.playMidiNote({ synth, 60, 0.9f, true });
                rig.engine.playMidiNote({ synth, 60, 0.0f, false });
            }
            expect(play(2) > 0.001f, "heard");
            play(100);
            expect(play(2) == 0.0f, "ended");
        }

        beginTest("A watched effect passes on its output");
        {
            ImpulseRig rig(48000.0);
            const auto eq = rig.session.run("effect.add", makeArgs({ { "track", rig.session.project().master().id }, { "type", "eq" } })).id();
            rig.session.addNote(rig.pattern, rig.channel, 0);
            rig.update();
            auto* state = rig.engine.effectState(eq);
            expect(state != nullptr && rig.engine.effectState(eq + 1000) == nullptr);
            if (state != nullptr) {
                std::vector<float> read((size_t) SpectrumTap::size);
                juce::AudioBuffer<float> block(2, 1000);
                rig.engine.play();
                rig.engine.process(block.getArrayOfWritePointers(), 2, 1000);
                state->tap.read(read.data());
                expect(std::all_of(read.begin(), read.end(), [](float v) { return v == 0.0f; }), "not while nobody watches");
                rig.engine.seek(0);
                state->tap.watched = true;
                rig.engine.process(block.getArrayOfWritePointers(), 2, 1000);
                state->tap.read(read.data());
                const auto peak = std::max_element(read.begin(), read.end(), [](float a, float b) { return std::abs(a) < std::abs(b); });
                expect(std::abs(*peak) > 0.1f);
                expectEquals((int) (peak - read.begin()), SpectrumTap::size - 1000, "oldest first");
            }
        }

        beginTest("Counting in delays the song by whole beats");
        {
            ImpulseRig rig(48000.0);
            rig.session.addNote(rig.pattern, rig.channel, 0);
            rig.update();
            rig.engine.play(4); // at 120 BPM: four times 24000 samples
            juce::AudioBuffer<float> block(2, 700);
            int position = 0, rolled = -1, clicks = 0;
            while (position < 4 * 24000 + 700) {
                if (const int from = rig.engine.rollingFrom(700); rolled < 0 && from < 700)
                    rolled = position + from;
                rig.engine.process(block.getArrayOfWritePointers(), 2, 700);
                for (int i = 0; i < 700; ++i) {
                    const bool quiet = std::abs(block.getSample(0, i)) < 1.0e-3f;
                    if (position + i < 96000 && (position + i) % 24000 == 5)
                        clicks += ! quiet;
                }
                position += 700;
            }
            expectEquals(clicks, 4);
            expectEquals(rolled, 96000, "recording starts with the song");
            expectWithinAbsoluteError(rig.engine.position(), (position - 96000) / 25.0, 1.0);
            // Stopping during the count forgets it
            rig.engine.stop();
            rig.engine.process(block.getArrayOfWritePointers(), 2, 700);
            rig.engine.seek(0);
            rig.engine.play(4);
            rig.engine.process(block.getArrayOfWritePointers(), 2, 700);
            rig.engine.stop();
            rig.engine.process(block.getArrayOfWritePointers(), 2, 700);
            rig.engine.play();
            expectEquals(rig.engine.rollingFrom(700), 0);
            rig.engine.process(block.getArrayOfWritePointers(), 2, 700);
            expectGreaterThan(rig.engine.position(), 20.0);
        }

        beginTest("Mute, solo and routing");
        {
            ImpulseRig rig(44100.0);
            rig.session.addNote(rig.pattern, rig.channel, 0);
            const auto insert = rig.session.project().mixer[1].id, other = rig.session.project().mixer[2].id;
            const auto count = [&] {
                rig.engine.prepare(44100.0); // fresh gains
                rig.update();
                rig.engine.seek(0);
                rig.engine.play();
                return (int) rig.onsets(4000).size();
            };
            const auto set = [&](const char* command, const char* key, Id id, const char* field, juce::var value) {
                expect(rig.session.run(command, makeArgs({ { key, id }, { field, value } })).ok());
            };
            set("channel.set", "channel", rig.channel, "mixerTrack", insert);
            expectEquals(count(), 1);
            set("mixer.set", "track", insert, "output", other);
            expectEquals(count(), 1, "through a bus");
            set("mixer.set", "track", other, "solo", true);
            expectEquals(count(), 1, "a soloed bus keeps its inputs");
            set("mixer.set", "track", other, "solo", false);
            set("mixer.set", "track", rig.session.project().mixer[3].id, "solo", true);
            expectEquals(count(), 0, "another track is soloed");
            rig.session.store.undo();
            set("channel.set", "channel", rig.channel, "mute", true);
            expectEquals(count(), 0, "muted");
        }

        beginTest("Sends, and slow plugins that everything else waits for");
        {
            /** Late by 1000 samples, and honest about it. */
            struct Late : Effect {
                void prepare(double) override {}
                void process(juce::AudioBuffer<float>& audio, int n, const ProcessContext&) override { line.process(audio, n); }
                void reset() override {}
                int latency() const override { return 1000; }
                DelayLine line { 1000 };
            };
            struct Provider : PluginProvider {
                std::unique_ptr<Instrument> createPluginInstrument(const Device&, double) override { return {}; }
                std::unique_ptr<Effect> createPluginEffect(const Device&, double) override { return std::make_unique<Late>(); }
            } provider;
            ImpulseRig rig(48000.0);
            auto& s = rig.session;
            const auto a = s.project().mixer[1].id, b = s.project().mixer[2].id;
            for (auto id : { a, b })
                s.run("mixer.set", makeArgs({ { "track", id }, { "volume", 1.0 } }));
            s.run("channel.set", makeArgs({ { "channel", rig.channel }, { "mixerTrack", a } }));
            s.run("mixer.send", makeArgs({ { "track", a }, { "target", b }, { "amount", 0.5 } }));
            s.addNote(rig.pattern, rig.channel, 240);
            const auto render = [&] {
                Engine engine([&](const juce::String&, const SampleVariant&) { return rig.impulse; }, &provider);
                engine.prepare(48000.0);
                engine.setProject(s.project());
                PlaybackSettings settings;
                settings.pattern = rig.pattern;
                engine.setPlayback(settings);
                engine.play();
                juce::AudioBuffer<float> all(2, 48000), block(2, 480);
                for (int i = 0; i < 100; ++i) {
                    engine.process(block.getArrayOfWritePointers(), 2, 480);
                    for (int c = 0; c < 2; ++c)
                        all.copyFrom(c, i * 480, block, c, 0, 480);
                }
                std::vector<std::pair<int, float>> found;
                for (int i = 0; i < 48000; ++i)
                    if (std::abs(all.getSample(0, i)) > 1.0e-3f)
                        found.emplace_back(i, all.getSample(0, i));
                return found;
            };
            const auto level = [](const std::vector<std::pair<int, float>>& f) { return f.empty() ? 0.0f : f.front().second; };
            auto found = render();
            expectEquals((int) found.size(), 1);
            const int position = found.empty() ? 0 : found.front().first;
            const float mixed = level(found);
            s.run("mixer.send", makeArgs({ { "track", a }, { "target", b }, { "remove", true } }));
            expectWithinAbsoluteError(mixed, level(render()) * 1.5f, 0.001f);
            s.store.undo();

            s.run("effect.add", makeArgs({ { "track", b }, { "type", "plugin" }, { "pluginId", "late" } }));
            found = render();
            expectEquals((int) found.size(), 1, "both paths arrive together");
            expectEquals(found.empty() ? 0 : found.front().first, position + 1000);
            expectWithinAbsoluteError(level(found), mixed, 0.001f);

            s.run("mixer.set", makeArgs({ { "track", b }, { "solo", true } }));
            expect(! render().empty(), "soloing the target keeps what feeds it");
        }

        beginTest("A compressor can listen to another track");
        {
            test::Session s;
            SampleLibrary library;
            const auto a = s.project().mixer[1].id, b = s.project().mixer[2].id;
            const auto addTone = [&](Id track, int start, int length) {
                const auto channel = s.run("channel.add", makeArgs({ { "instrument", "synth" }, { "mixerTrack", track }, { "volume", 1.0 } })).id();
                s.run("notes.add", makeArgs({ { "pattern", s.pattern() }, { "channel", channel }, { "notes", juce::Array<juce::var> { makeArgs({ { "start", start }, { "length", length }, { "key", 57 } }) } } }));
            };
            addTone(b, 0, 3840);
            addTone(a, 1920, 960); // the third beat only
            const auto device = s.run("effect.add", makeArgs({ { "track", b }, { "type", "compressor" }, { "params", makeArgs({ { "threshold", -40 }, { "ratio", 20 }, { "attack", 1 }, { "release", 20 } }) } })).id();
            const auto set = [&](Id source) { return s.run("device.set", makeArgs({ { "device", device }, { "sidechain", source } })); };
            const auto levelOfB = [&](double beat) {
                RenderOptions options;
                options.sampleRate = 48000;
                options.songMode = false;
                options.pattern = s.pattern();
                juce::AudioBuffer<float> all(2, 48000 * 4);
                all.clear();
                int position = 0;
                const auto collect = [&](const juce::AudioBuffer<float>& block, int n) {
                    for (int c = 0; c < 2; ++c)
                        if (position + n <= all.getNumSamples())
                            all.copyFrom(c, position, block, c, 0, n);
                    position += n;
                    return true;
                };
                expect(OfflineRenderer(s.project(), options, library).run(nullptr, { { b, collect } }, nullptr).wasOk());
                return all.getRMSLevel(0, (int) (beat * 24000), 9600);
            };
            expect(set(a).ok());
            const float free = levelOfB(1.5), ducked = levelOfB(2.3), after = levelOfB(3.5);
            expectWithinAbsoluteError(after / free, 1.0f, 0.1f);
            expect(ducked < free * 0.3f, "ducked by the other track: " + juce::String(ducked / free));
            expect(! s.run("mixer.set", makeArgs({ { "track", b }, { "output", a } })).ok(), "a loop through the sidechain is refused");
            expect(! s.run("mixer.send", makeArgs({ { "track", b }, { "target", a } })).ok());
            auto copy = s.project();
            expect(ProjectSerializer::fromVar(ProjectSerializer::toVar(s.project()), copy).wasOk() && copy == s.project());
            expect(set(0).ok());
            expectWithinAbsoluteError(levelOfB(2.3) / levelOfB(1.5), 1.0f, 0.1f);
            expect(s.run("mixer.send", makeArgs({ { "track", b }, { "target", a } })).ok());
            expect(! set(a).ok(), "nor the other way round");
            s.store.undo();
            set(a);
            s.run("mixer.remove", makeArgs({ { "track", a } }));
            expectEquals(s.project().findDevice(device)->sidechain, 0);
            const auto eq = s.run("effect.add", makeArgs({ { "track", b }, { "type", "eq" } })).id();
            expect(! s.run("device.set", makeArgs({ { "device", eq }, { "sidechain", s.project().master().id } })).ok());
        }

        beginTest("Notes end at their length, also when edited or stopped while sounding");
        {
            test::Session s;
            SampleLibrary library;
            Engine engine([&](const juce::String& p, const SampleVariant& v) { return library.getNow(p, v); });
            engine.prepare(44100.0);
            const auto synthChannel = s.channel(4);
            s.run("channel.set", makeArgs({ { "channel", synthChannel }, { "params", makeArgs({ { "release", 5 }, { "sustain", 1 } }) } }));
            s.addNote(s.pattern(), synthChannel, 0, 60, ticksPerBeat); // half a second at 120 BPM
            const auto update = [&] {
                engine.setProject(s.project());
                PlaybackSettings p;
                p.pattern = s.pattern();
                engine.setPlayback(p);
            };
            const auto magnitude = [&](int samples) {
                juce::AudioBuffer<float> b(2, samples);
                engine.process(b.getArrayOfWritePointers(), 2, samples);
                return b.getMagnitude(0, samples);
            };
            update();
            engine.play();
            expect(magnitude(20000) > 0.05f);
            magnitude(3000);
            expect(magnitude(10000) < 1.0e-3f, "silent after the note");

            engine.seek(0);
            expect(magnitude(4000) > 0.05f);
            s.run("notes.remove", makeArgs({ { "pattern", s.pattern() }, { "channel", synthChannel } }));
            update();
            magnitude(20000);
            expect(magnitude(5000) < 1.0e-3f, "deleted while sounding");

            s.store.undo();
            update();
            engine.seek(0);
            expect(magnitude(4000) > 0.05f);
            engine.stop();
            magnitude(1000);
            expect(magnitude(4000) < 1.0e-3f, "stopped while sounding");
        }

        beginTest("Audio clips start, end and seek precisely");
        {
            ImpulseRig rig(48000.0);
            auto ramp = std::make_shared<SampleData>();
            ramp->audio.setSize(1, 48000);
            for (int i = 0; i < 48000; ++i)
                ramp->audio.setSample(0, i, (float) (i + 1) / 48000.0f);
            ramp->sampleRate = 48000.0;
            rig.impulse = ramp;
            const auto sample = rig.session.run("sample.add", makeArgs({ { "path", "C:/ramp.wav" } })).id();
            rig.session.addClip("audio", sample, rig.session.track(), 960, 960); // one beat = 24000 samples
            rig.update(true);
            const auto valueAt = [&](int tick, int sampleOffset) {
                rig.engine.seek(tick);
                rig.engine.play();
                juce::AudioBuffer<float> b(2, sampleOffset + 1);
                rig.engine.process(b.getArrayOfWritePointers(), 2, sampleOffset + 1);
                return b.getSample(0, sampleOffset);
            };
            expectWithinAbsoluteError(valueAt(0, 23999), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError(valueAt(0, 24000 + 12000), 0.25f, 1.0e-3f);
            expectWithinAbsoluteError(valueAt(1440, 0), 0.25f, 1.0e-3f, "seeking into the clip");
            expectWithinAbsoluteError(valueAt(0, 48000), 0.0f, 1.0e-6f, "after the end");
        }

        beginTest("Stretching and transposing audio");
        {
            constexpr double rate = 44100.0;
            SampleData tone;
            tone.sampleRate = rate;
            tone.audio.setSize(2, 88200);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 88200; ++i)
                    tone.audio.setSample(c, i, 0.5f * (float) std::sin(juce::MathConstants<double>::twoPi * 440.0 * i / rate));
            for (const double speed : { 0.25, 0.5, 0.8, 1.0, 1.37, 2.0, 4.0 })
                for (const double pitch : { -12.0, 0.0, 7.0 }) {
                    const auto made = makeVariant(tone, { speed, pitch, false });
                    const auto what = juce::String(speed) + "x, " + juce::String(pitch) + " semitones";
                    expect(std::abs(made->length() - 88200 / speed) <= 3, what + ": length " + juce::String(made->length()));
                    const double expected = 440.0 * std::pow(2.0, pitch / 12.0);
                    // Short enough that rounding to whole samples between pieces does not add up.
                    const int from = made->length() / 4, count = std::min(22050, made->length() / 2);
                    expectWithinAbsoluteError(levelAt(made->audio, from, count, expected, rate, 1), 0.5f, 0.06f, what);
                    expect(made->audio.getMagnitude(0, made->length()) < 0.75f, what + ": peak");
                }
            // A click stays where it belongs.
            SampleData click;
            click.sampleRate = rate;
            click.audio.setSize(1, 44100);
            click.audio.clear();
            for (int i = 0; i < 200; ++i)
                click.audio.setSample(0, 22050 + i, 1.0f - (float) i / 200.0f);
            const auto slow = makeVariant(click, { 0.5, 0.0, false });
            int loudest = 0;
            for (int i = 0; i < slow->length(); ++i)
                if (std::abs(slow->audio.getSample(0, i)) > std::abs(slow->audio.getSample(0, loudest)))
                    loudest = i;
            expect(std::abs(loudest - 44100) < 900, "click at " + juce::String(loudest));
            const auto reversed = makeVariant(click, { 1.0, 0.0, true });
            expectWithinAbsoluteError(reversed->audio.getSample(0, 44099 - 22050), 1.0f, 1.0e-6f);
            expect(makeVariant(click, { 0.5, 0.0, false }, std::make_unique<std::atomic<bool>>(true).get()) == nullptr);
            expectWithinAbsoluteError(guessTempo(3.75, "Loop"), 128.0, 0.01);
            expectWithinAbsoluteError(guessTempo(1.0, "Beat_93.5 BPM dry"), 93.5, 0.01);
            for (const int tiny : { 1, 7, 300 }) {
                SampleData small;
                small.audio.setSize(1, tiny);
                small.audio.clear();
                small.audio.setSample(0, 0, 1.0f);
                for (const double speed : { 0.25, 4.0 }) {
                    const auto made = makeVariant(small, { speed, 5.0, true });
                    expect(made != nullptr && made->length() >= 1 && std::isfinite(made->audio.getMagnitude(0, made->length())));
                }
            }
        }

        beginTest("Audio clips may start between two samples, and invalid sound does no lasting harm");
        for (const bool faulty : { false, true }) {
            ImpulseRig rig(44100.0);
            auto constant = std::make_shared<SampleData>();
            constant->audio.setSize(1, 44100);
            for (int i = 0; i < 44100; ++i)
                constant->audio.setSample(0, i, i % 100 < 50 ? 0.5f : -0.5f);
            if (faulty)
                constant->audio.setSample(0, 3, std::numeric_limits<float>::quiet_NaN());
            constant->sampleRate = 44100.0;
            rig.impulse = constant;
            const auto sample = rig.session.run("sample.add", makeArgs({ { "path", "C:/tone.wav" } })).id();
            const auto master = rig.session.project().master().id;
            for (const auto& type : deviceTypes()) // everything with a memory would stay silent
                if (type.kind == DeviceType::Kind::effect && type.id != "gate")
                    rig.session.run("effect.add", makeArgs({ { "track", master }, { "type", type.id } }));
            rig.session.run("project.set", makeArgs({ { "bpm", 102.0 } }));
            for (int i = 1; i < 6; ++i)
                rig.session.addClip("audio", sample, rig.session.track(), i * 1111, 1000);
            rig.update(true);
            rig.engine.play();
            juce::AudioBuffer<float> b(2, 44100 * 5);
            rig.engine.process(b.getArrayOfWritePointers(), 2, b.getNumSamples());
            expect(isFinite(b, b.getNumSamples()));
            expect((rig.engine.invalidBlocks() > 0) == faulty);
            for (int i = 1; i < 6; ++i) {
                const float level = b.getMagnitude(0, (int) ((i * 1111 + 500) * 44100.0 * 60 / 102 / 960), 2000);
                expect(level > 0.05f, "clip " + juce::String(i) + " is heard at " + juce::String(level));
            }
        }

        beginTest("Audio clips fade, follow the tempo and keep their place when split");
        {
            test::Session s;
            SampleLibrary library;
            const juce::TemporaryFile file(".wav");
            {
                juce::WavAudioFormat format;
                std::unique_ptr<juce::OutputStream> stream = file.getFile().createOutputStream();
                const auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions {}.withSampleRate(48000).withNumChannels(1).withBitsPerSample(24));
                juce::AudioBuffer<float> tone(1, 96000); // one bar at 120 BPM; the second half is twice as loud
                for (int i = 0; i < 96000; ++i)
                    tone.setSample(0, i, (i < 48000 ? 0.25f : 0.5f) * (float) std::sin(juce::MathConstants<double>::twoPi * 440.0 * i / 48000.0));
                writer->writeFromAudioSampleBuffer(tone, 0, 96000);
            }
            const auto sample = s.run("sample.add", makeArgs({ { "path", file.getFile().getFullPathName() } })).id();
            const auto clip = (int) s.addClip("audio", sample, s.track(), 0, 3840).output["ids"][0];
            const auto set = [&](std::initializer_list<std::pair<const char*, juce::var>> values) {
                auto* o = new juce::DynamicObject();
                o->setProperty("id", clip);
                for (const auto& [name, value] : values)
                    o->setProperty(name, value);
                expect(s.run("clips.set", makeArgs({ { "clips", juce::Array<juce::var> { juce::var(o) } } })).ok());
            };
            const auto level = [&](const juce::AudioBuffer<float>& b, double seconds) { return b.getMagnitude(0, (int) (seconds * 48000), 2400); };
            const auto render = [&] {
                RenderOptions options;
                options.sampleRate = 48000;
                return OfflineRenderer(s.project(), options, library).renderToBuffer();
            };
            const auto plain = render();
            const float quiet = level(plain, 0.5), loud = level(plain, 1.5);
            expectWithinAbsoluteError(loud / quiet, 2.0f, 0.01f);

            set({ { "fadeIn", 960 }, { "fadeOut", 960 } });
            auto audio = render();
            expect(level(audio, 0.0) < quiet * 0.2f && level(audio, 1.94) < loud * 0.2f);
            expectWithinAbsoluteError(level(audio, 0.225), quiet * 0.7071f, quiet * 0.08f, "the middle of the fade");
            expectWithinAbsoluteError(level(audio, 0.75), quiet, quiet * 0.01f);

            set({ { "fadeIn", 0 }, { "fadeOut", 0 }, { "reverse", true } });
            audio = render();
            expectWithinAbsoluteError(level(audio, 0.5), loud, loud * 0.01f);
            expectWithinAbsoluteError(level(audio, 1.5), quiet, quiet * 0.01f);

            set({ { "reverse", false }, { "tempo", 120 } });
            s.run("project.set", makeArgs({ { "bpm", 90 } })); // one bar now lasts 2.667 s
            audio = render();
            expectWithinAbsoluteError(level(audio, 1.2), quiet, quiet * 0.05f);
            expectWithinAbsoluteError(level(audio, 1.45), loud, loud * 0.05f);
            expectWithinAbsoluteError(level(audio, 2.55), loud, loud * 0.05f);
            expect(levelAt(audio, 72000, 48000, 440.0, 48000.0) > loud * 0.9f, "the pitch stays");

            expect(s.run("clip.split", makeArgs({ { "clip", clip }, { "at", 1920 } })).ok());
            const auto& clips = *s.project().clips;
            expectWithinAbsoluteError(clips[1].audioOffset, 1.0, 1.0e-6);
            audio = render();
            expectWithinAbsoluteError(level(audio, 1.2), quiet, quiet * 0.05f, "split");
            expectWithinAbsoluteError(level(audio, 1.45), loud, loud * 0.05f, "split");
            auto copy = s.project();
            expect(ProjectSerializer::fromVar(ProjectSerializer::toVar(s.project()), copy).wasOk() && copy == s.project());
        }

        beginTest("Automation controls parameters and holds its last value");
        {
            test::Session s;
            const auto master = s.project().master().id;
            const auto a = s.run("automation.add", makeArgs({ { "target", master }, { "param", "volume" }, { "points", juce::Array<juce::var> {
                makeArgs({ { "tick", 0 }, { "value", 0.0 } }), makeArgs({ { "tick", 3840 }, { "value", 1.0 } }) } } }));
            expect(a.ok(), a.error());
            s.addClip("automation", a.id(), s.track(), 0, 3840);
            RenderPlan::AutomationClip clip { 0, 3840, 0, s.project().automations[0] };
            expectWithinAbsoluteError(clip.curve.valueAt(1920), 0.5f, 1.0e-6f);

            const auto tempo = s.run("automation.add", makeArgs({ { "target", 0 }, { "param", "bpm" } })).id();
            s.addClip("automation", tempo, s.track(1), 0, 3840);
            s.run("automation.set", makeArgs({ { "automation", tempo }, { "points", juce::Array<juce::var> {
                makeArgs({ { "tick", 0 }, { "value", tempoSpec().normalise(240.0f) } }) } } }));
            Engine engine([](const juce::String&, const SampleVariant&) { return SamplePtr(); });
            engine.prepare(48000.0);
            engine.setProject(s.project());
            PlaybackSettings p;
            p.songMode = true;
            engine.setPlayback(p);
            engine.play();
            juce::AudioBuffer<float> b(2, 480);
            for (int i = 0; i < 10; ++i)
                engine.process(b.getArrayOfWritePointers(), 2, 480);
            expectWithinAbsoluteError(engine.currentTempo(), 240.0, 0.01);
            expectWithinAbsoluteError(engine.position(), 4800.0 / 48000.0 * 4.0 * 960.0, 0.1);

            // A second curve for the same parameter: the clip that started last applies, whichever curve is newer
            const auto flat = [&](double bpm) {
                return s.run("automation.add", makeArgs({ { "target", 0 }, { "param", "bpm" }, { "points", juce::Array<juce::var> { makeArgs({ { "tick", 0 }, { "value", tempoSpec().normalise((float) bpm) } }) } } })).id();
            };
            s.addClip("automation", flat(90.0), s.track(2), 3840, 960);
            s.addClip("automation", tempo, s.track(1), 7680, 960);
            engine.setProject(s.project());
            for (const auto& [tick, bpm] : { std::pair<int, double> { 100, 240.0 }, { 4000, 90.0 }, { 7000, 90.0 }, { 8000, 240.0 } }) {
                engine.seek(tick);
                engine.process(b.getArrayOfWritePointers(), 2, 480);
                expectWithinAbsoluteError(engine.currentTempo(), bpm, 0.01, "at " + juce::String(tick));
            }
        }

        beginTest("Send levels can be automated");
        {
            ImpulseRig rig(48000.0);
            auto& s = rig.session;
            const auto from = s.run("mixer.add", {}).id(), to = s.run("mixer.add", {}).id();
            s.run("channel.set", makeArgs({ { "channel", rig.channel }, { "mixerTrack", from } }));
            s.run("mixer.set", makeArgs({ { "track", from }, { "volume", 1.0 } }));
            expect(! s.run("automation.add", makeArgs({ { "target", from }, { "param", sendParam(to) } })).ok(), "there is no such send yet");
            s.run("mixer.send", makeArgs({ { "track", from }, { "target", to }, { "amount", 1.0 } }));
            for (int beat = 0; beat < 4; ++beat)
                s.addNote(rig.pattern, rig.channel, beat * 960);
            s.addClip("pattern", rig.pattern, s.track(), 0, 3840);
            const auto curve = s.run("automation.add", makeArgs({ { "target", from }, { "param", sendParam(to) }, { "points", juce::Array<juce::var> {
                makeArgs({ { "tick", 0 }, { "value", 0.0 } }), makeArgs({ { "tick", 1800 }, { "value", 0.0 } }), makeArgs({ { "tick", 1801 }, { "value", 1.0 } }) } } }));
            expect(curve.ok(), curve.error());
            expect(s.project().automations[0].name.contains("Send to"));
            s.addClip("automation", curve.id(), s.track(1), 0, 3840);
            rig.update(true);
            rig.engine.play();
            juce::AudioBuffer<float> b(2, 24000);
            for (const bool heard : { false, false, true, true }) {
                rig.engine.process(b.getArrayOfWritePointers(), 2, 24000);
                const float level = rig.engine.trackState(to)->left.take(), source = rig.engine.trackState(from)->left.take();
                expect(source > 0.1f);
                expectWithinAbsoluteError(level, heard ? source * maxVolume * 0.8f : 0.0f, 1.0e-4f, "both faders count");
            }
            s.run("mixer.send", makeArgs({ { "track", from }, { "target", to }, { "remove", true } }));
            expect(s.project().automations.empty() && s.project().clips->size() == 1, "the curve goes with the send");
        }
    }
};
static EngineTests engineTests;

struct DeviceTests : juce::UnitTest {
    DeviceTests() : UnitTest("Devices", "Devices") {}

    static constexpr double rate = 48000.0;

    /** Runs an effect over a stereo sine and returns the result. */
    juce::AudioBuffer<float> process(const juce::String& type, std::map<int, float> values, double hz, float level, int length = 48000) {
        auto effect = createEffect(type);
        effect->prepare(rate);
        auto params = findDeviceType(type)->defaults();
        for (const auto& [index, value] : values)
            params[(size_t) index] = value;
        juce::AudioBuffer<float> audio(2, length), block(2, maxBlockSize);
        for (int start = 0; start < length; start += maxBlockSize) {
            const int n = std::min(maxBlockSize, length - start);
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c)
                    block.setSample(c, i, hz > 0 ? level * (float) std::sin(juce::MathConstants<double>::twoPi * hz * (start + i) / rate)
                                                 : start + i == 0 ? level : 0.0f);
            effect->process(block, n, { params, nullptr, 120.0, 0.0, true });
            for (int c = 0; c < 2; ++c)
                audio.copyFrom(c, start, block, c, 0, n);
        }
        return audio;
    }
    float gainDb(const juce::String& type, std::map<int, float> values, double hz, float level = 0.25f) {
        const auto out = process(type, std::move(values), hz, level);
        return gainToDb(levelAt(out, 24000, 24000, hz, rate) / level);
    }

    void testCutGroups() {
        beginTest("A cut group ends the notes of its other channels");
        const double rate = 48000.0;
        for (const juce::String type : { "sampler", "synth", "fm" }) {
            ImpulseRig rig(rate);
            auto tone = std::make_shared<SampleData>();
            tone->audio.setSize(1, 200000);
            for (int i = 0; i < 200000; ++i)
                tone->audio.setSample(0, i, (float) std::sin(juce::MathConstants<double>::twoPi * 440.0 * i / rate));
            tone->sampleRate = rate;
            rig.impulse = tone;
            auto& s = rig.session;
            // The open hat sounds long after its note, the closed hat is not heard at all
            const Id open = rig.channel, closed = s.channel(1), other = s.channel(2);
            for (const Id c : { open, closed, other })
                s.run("channel.set", makeArgs({ { "channel", c }, { "mixerTrack", s.project().master().id }, { "volume", c == open ? 1.0 : 0.0 } }));
            s.run("channel.setInstrument", makeArgs({ { "channel", open }, { "instrument", type } }));
            if (type == "sampler")
                s.run("channel.set", makeArgs({ { "channel", open }, { "sample", "C:/tone.wav" } }));
            s.run("device.set", makeArgs({ { "device", s.project().findChannel(open)->instrument.id }, { "params", makeArgs({ { "release", 3000 } }) } }));
            const auto group = [&](Id c, int g) { expect(s.run("channel.set", makeArgs({ { "channel", c }, { "cutGroup", g } })).ok()); };
            const auto render = [&] {
                rig.update();
                rig.engine.seek(0);
                rig.engine.play();
                juce::AudioBuffer<float> b(2, 48000);
                rig.engine.process(b.getArrayOfWritePointers(), 2, b.getNumSamples());
                rig.engine.stop();
                juce::AudioBuffer<float> rest(2, 192000);
                rig.engine.process(rest.getArrayOfWritePointers(), 2, rest.getNumSamples());
                return b;
            };
            const auto at = [&](const juce::AudioBuffer<float>& b, int from, int n) { return b.getMagnitude(0, from, n); };
            s.run("project.set", makeArgs({ { "bpm", 120.0 } })); // a beat is 24000 samples
            s.addNote(rig.pattern, open, 0, 60, 240);
            const auto free = render();
            s.addNote(rig.pattern, closed, 960, 60, 240);
            const auto ungrouped = render();
            expect(at(free, 24500, 5000) > 0.02f, type + ": rings on");
            expect(at(ungrouped, 24500, 5000) > 0.02f, type + ": no group, no cut");
            group(open, 1);
            group(other, 1);
            expect(at(render(), 24500, 5000) > 0.02f, type + ": the other channel is not in the group");
            group(closed, 2);
            expect(at(render(), 24500, 5000) > 0.02f, type + ": another group");
            group(closed, 1);
            const auto cut = render();
            float early = 0.0f, jump = 0.0f, usual = 0.0f;
            for (int i = 0; i < 24000; ++i)
                early = std::max(early, std::abs(cut.getSample(0, i) - free.getSample(0, i)));
            for (int i = 23000; i < 25000; ++i) {
                jump = std::max(jump, std::abs(cut.getSample(0, i) - cut.getSample(0, i - 1)));
                usual = std::max(usual, std::abs(free.getSample(0, i) - free.getSample(0, i - 1)));
            }
            expect(early < 1.0e-6f, type + ": nothing changes before the note");
            expect(at(cut, 24000, 20) > 0.01f, type + ": fades instead of clicking");
            expect(jump <= usual * 1.15f, type + ": no click, " + juce::String(jump) + " / " + juce::String(usual));
            // The FM synthesizer keeps its output centred with a slow filter, which settles inaudibly (8 Hz) for a moment
            const float rest = type == "fm" ? 0.01f : 1.0e-3f;
            expect(at(cut, 24500, 20000) < rest, type + ": then silent, " + juce::String(at(cut, 24500, 20000)));
            expect(at(cut, 30000, 15000) < 1.0e-3f, type + ": and stays silent");

            s.run("channel.set", makeArgs({ { "channel", closed }, { "mute", true } }));
            expect(at(render(), 24500, 5000) > 0.02f, type + ": a muted channel cuts nothing");
            s.run("channel.set", makeArgs({ { "channel", closed }, { "mute", false } }));

            // Notes that start together do not cut each other
            s.addNote(rig.pattern, open, 0, 67, 240);
            const auto chord = render();
            expect(levelAt(chord, 4000, 9600, type == "sampler" ? 440.0 : 261.63, rate) > 0.01f
                   && levelAt(chord, 4000, 9600, (type == "sampler" ? 440.0 : 261.63) * std::pow(2.0, 7.0 / 12.0), rate) > 0.01f, type + ": a chord stays whole");

            // Played by hand, in the same block
            rig.engine.setProject(s.project());
            juce::AudioBuffer<float> live(2, 24000);
            rig.engine.playNote({ open, 60, 1.0f, true });
            rig.engine.process(live.getArrayOfWritePointers(), 2, 24000);
            expect(at(live, 12000, 12000) > 0.02f, type + ": held by hand");
            rig.engine.playNote({ closed, 60, 1.0f, true });
            rig.engine.process(live.getArrayOfWritePointers(), 2, 24000);
            expect(at(live, 1000, 5000) < rest && at(live, 6000, 18000) < 1.0e-3f, type + ": cut by hand");
        }
    }

    void runTest() override {
        beginTest("The synthesizer plays in tune");
        for (int wave = 0; wave < 5; ++wave) {
            auto synthesizer = createInstrument("synth");
            synthesizer->prepare(rate);
            auto params = findDeviceType("synth")->defaults();
            params[synth::osc1Wave] = params[synth::osc2Wave] = (float) wave;
            params[synth::osc2Detune] = 0;
            params[synth::sustain] = 1;
            juce::AudioBuffer<float> audio(2, 24000), block(2, maxBlockSize);
            const NoteEvent on { 0, true, 69, 1.0f, 1 };
            for (int start = 0; start < 24000; start += maxBlockSize) {
                const int n = std::min(maxBlockSize, 24000 - start);
                block.clear();
                synthesizer->process(block, n, start == 0 ? std::span(&on, 1) : std::span<const NoteEvent>(), { params, nullptr, 120.0, 0.0, true });
                for (int c = 0; c < 2; ++c)
                    audio.copyFrom(c, start, block, c, 0, n);
            }
            const float a4 = levelAt(audio, 4000, 20000, 440.0, rate);
            expect(a4 > 0.05f, "wave " + juce::String(wave) + " level " + juce::String(a4));
            expect(levelAt(audio, 4000, 20000, 466.16, rate) < a4 * 0.02f, "a semitone up");
            expect(audio.getMagnitude(0, 24000) < 1.0f, "no clipping");
        }

        beginTest("The fast sine is exact enough");
        {
            double worst = 0.0;
            for (int i = -400000; i <= 400000; ++i) {
                const float x = (float) i / 100003.0f;
                worst = std::max(worst, std::abs(sineOf(x) - std::sin(juce::MathConstants<double>::twoPi * (double) x)));
            }
            expect(worst < 6.0e-6, juce::String(worst * 1.0e6) + " millionths");
        }

        beginTest("The FM synthesizer plays in tune, adds overtones and does not alias");
        {
            const auto play = [&](int key, std::initializer_list<std::pair<int, float>> values) {
                auto synthesizer = createInstrument("fm");
                synthesizer->prepare(rate);
                auto params = findDeviceType("fm")->defaults();
                params[fm::spread] = 0;
                params[fm::sustain] = params[fm::sustainB] = params[fm::sustainC] = 1;
                params[fm::amountB] = params[fm::amountC] = 0;
                for (const auto& [index, value] : values)
                    params[(size_t) index] = value;
                juce::AudioBuffer<float> audio(2, maxBlockSize * 96), block(2, maxBlockSize);
                const NoteEvent on { 0, true, key, 1.0f, 1 };
                for (int start = 0; start < audio.getNumSamples(); start += maxBlockSize) {
                    block.clear();
                    synthesizer->process(block, maxBlockSize, start == 0 ? std::span(&on, 1) : std::span<const NoteEvent>(), { params, nullptr, 120.0, 0.0, true });
                    for (int c = 0; c < 2; ++c)
                        audio.copyFrom(c, start, block, c, 0, maxBlockSize);
                }
                return audio;
            };
            const auto level = [&](const juce::AudioBuffer<float>& audio, double hz) { return levelAt(audio, 4000, 20000, hz, rate); };
            const auto pure = play(69, {});
            const float a4 = level(pure, 440.0);
            expect(a4 > 0.15f && level(pure, 880.0) < a4 * 0.001f, "one sine without modulation");
            const auto coloured = play(69, { { fm::amountB, 0.4f }, { fm::ratioB, 1.0f } });
            expect(level(coloured, 880.0) > a4 * 0.1f && level(coloured, 660.0) < a4 * 0.01f, "whole ratios give a harmonic sound");
            const auto drifting = play(69, { { fm::amountB, 0.4f }, { fm::ratioB, 1.0f }, { fm::spread, 2.0f } });
            float mean = 0.0f;
            for (int i = 24000 - 4800; i < 24000; ++i)
                mean += drifting.getSample(0, i) / 4800.0f;
            expect(std::abs(mean) < a4 * 0.02f, "centred on zero, " + juce::String(mean / a4));
            const auto bell = play(69, { { fm::amountB, 0.4f }, { fm::ratioB, 3.5f } });
            expect(level(bell, 440.0 * 4.5) > a4 * 0.1f && level(bell, 440.0 * 2.5) > a4 * 0.1f, "others do not");
            for (int routing = 0; routing < 3; ++routing) {
                const auto high = play(93, { { fm::algorithm, (float) routing }, { fm::amountB, 1.0f }, { fm::ratioB, 3.0f }, { fm::amountC, 0.5f }, { fm::ratioC, 5.0f } }); // 1760 Hz
                float folded = 0.0f;
                for (int k = 0; k < 13; ++k)
                    folded = std::max(folded, level(high, 1760.0 * (k + 0.5)));
                for (int k = 1; k < 13; ++k) // where partials above half the sample rate would come back
                    folded = std::max(folded, level(high, 48000.0 - 1760.0 * (k + 14)));
                expect(folded < a4 * 0.04f, "routing " + juce::String(routing) + ": " + juce::String(folded / a4));
            }
            juce::Random random(5);
            for (int i = 0; i < 40; ++i) {
                auto synthesizer = createInstrument("fm");
                synthesizer->prepare(rate);
                const auto& type = *findDeviceType("fm");
                auto params = type.defaults();
                for (size_t k = 0; k < params.size(); ++k)
                    params[k] = type.params[k].denormalise(random.nextInt(3) == 0 ? (float) random.nextInt(2) : random.nextFloat());
                params[fm::gain] = 0;
                juce::AudioBuffer<float> block(2, maxBlockSize);
                const NoteEvent on { 7, true, random.nextInt(128), 1.0f, 1 };
                float peak = 0.0f;
                bool finite = true;
                for (int n = 0; n < 60; ++n) {
                    block.clear();
                    synthesizer->process(block, maxBlockSize, n == 0 ? std::span(&on, 1) : std::span<const NoteEvent>(), { params, nullptr, 120.0, 0.0, true });
                    finite = finite && isFinite(block, maxBlockSize);
                    peak = std::max(peak, block.getMagnitude(0, maxBlockSize));
                }
                expect(finite && peak < 1.0f, juce::String(peak));
            }
        }

        beginTest("The sampler transposes by key");
        {
            auto sine = std::make_shared<SampleData>();
            sine->audio.setSize(1, 96000);
            for (int i = 0; i < 96000; ++i)
                sine->audio.setSample(0, i, (float) std::sin(juce::MathConstants<double>::twoPi * 440.0 * i / rate));
            sine->sampleRate = rate;
            auto player = createInstrument("sampler");
            player->prepare(rate);
            const auto params = findDeviceType("sampler")->defaults();
            juce::AudioBuffer<float> audio(2, maxBlockSize * 40), block(2, maxBlockSize);
            const NoteEvent on { 0, true, 72, 1.0f, 1 };
            for (int b = 0; b < 40; ++b) {
                block.clear();
                player->process(block, maxBlockSize, b == 0 ? std::span(&on, 1) : std::span<const NoteEvent>(), { params, sine.get(), 120.0, 0.0, true });
                audio.copyFrom(0, b * maxBlockSize, block, 0, 0, maxBlockSize);
            }
            expectWithinAbsoluteError(levelAt(audio, 1000, 9000, 880.0, rate), 1.0f, 0.02f);
        }

        beginTest("With one voice, overlapping notes slide and return without a new attack");
        for (const juce::String type : { "synth", "fm", "sampler" }) {
            auto sine = std::make_shared<SampleData>();
            sine->audio.setSize(1, 200000);
            for (int i = 0; i < 200000; ++i)
                sine->audio.setSample(0, i, (float) std::sin(juce::MathConstants<double>::twoPi * 440.0 * i / rate));
            sine->sampleRate = rate;
            const auto& spec = *findDeviceType(type);
            // The notes: 0..2 s at 440 Hz, 0.5..1 s an octave higher on top, then a separate one at 2.5 s
            const auto play = [&](bool mono, float glide) {
                auto player = createInstrument(type);
                player->prepare(rate);
                auto params = spec.defaults();
                const auto set = [&](const char* name, float value) { if (const int i = spec.indexOf(name); i >= 0) params[(size_t) i] = value; };
                for (const auto* name : { "osc1Wave", "osc2Wave", "osc2Detune", "envAmount", "amountB", "amountC", "spread", "oneShot" })
                    set(name, 0.0f);
                set("cutoff", 18000.0f);
                set("sustain", 1.0f);
                set("release", 20.0f);
                set("mono", mono ? 1.0f : 0.0f);
                set("glide", glide);
                const int key = type == "sampler" ? 60 : 69;
                const NoteEvent events[] = { { 0, true, key, 1.0f, 1 }, { 24000, true, key + 12, 1.0f, 2 }, { 48000, false, key + 12, 0.0f, 2 }, { 96000, false, key, 0.0f, 1 },
                                             { 120000, true, key + 12, 1.0f, 3 }, { 140000, false, key + 12, 0.0f, 3 } };
                juce::AudioBuffer<float> audio(2, 144000), block(2, maxBlockSize);
                size_t next = 0;
                for (int at = 0; at < 144000; at += maxBlockSize) {
                    const int n = std::min(maxBlockSize, 144000 - at);
                    std::vector<NoteEvent> now;
                    for (; next < std::size(events) && events[next].offset < at + n; ++next) {
                        now.push_back(events[next]);
                        now.back().offset -= at;
                    }
                    block.clear();
                    player->process(block, n, now, { params, sine.get(), 120.0, 0.0, true });
                    for (int c = 0; c < 2; ++c)
                        audio.copyFrom(c, at, block, c, 0, n);
                }
                return audio;
            };
            const auto level = [&](const juce::AudioBuffer<float>& a, int from, double hz) { return levelAt(a, from, 2400, hz, rate); };
            const auto many = play(false, 0.0f), one = play(true, 0.0f), sliding = play(true, 200.0f);
            const float full = level(many, 12000, 440.0);
            expect(full > 0.05f && level(many, 30000, 440.0) > full * 0.8f && level(many, 30000, 880.0) > full * 0.8f, type + ": both notes sound");
            for (const auto* a : { &one, &sliding }) {
                expect(level(*a, 40000, 880.0) > full * 0.8f && level(*a, 40000, 440.0) < full * 0.05f, type + ": only the new note");
                expect(level(*a, 64000, 440.0) > full * 0.8f && level(*a, 64000, 880.0) < full * 0.05f, type + ": back to the key that is still down");
                expect(a->getMagnitude(0, 100000, 19000) < 0.001f, type + ": silent after the last");
                expect(level(*a, 135000, 880.0) > full * 0.8f, type + ": plays again");
                float jump = 0.0f, steepest = 0.0f; // of a sine at 880 Hz
                for (int i = 20001; i < 95000; ++i)
                    jump = std::max(jump, std::abs(a->getSample(0, i) - a->getSample(0, i - 1)));
                steepest = a->getMagnitude(0, 30000, 10000) * (float) (juce::MathConstants<double>::twoPi * 880.0 / rate);
                expect(jump < steepest * 1.3f, type + ": no clicks, " + juce::String(jump / steepest));
            }
            // Halfway through the slide: six semitones up
            const auto crossings = [](const juce::AudioBuffer<float>& a, int from, int n) {
                int count = 0;
                for (int i = from + 1; i < from + n; ++i)
                    count += a.getSample(0, i - 1) < 0.0f && a.getSample(0, i) >= 0.0f;
                return count;
            };
            expectWithinAbsoluteError((float) crossings(sliding, 24000 + 4800 - 960, 1920), 1920.0f / (float) rate * 440.0f * std::sqrt(2.0f), 1.6f, type + ": halfway");
            expectWithinAbsoluteError((float) crossings(one, 24000 + 4800 - 960, 1920), 1920.0f / (float) rate * 880.0f, 1.6f, type + ": at once without glide");
        }

        beginTest("Channel pitch, its automation and the pitch wheel move every instrument");
        for (const juce::String type : { "synth", "fm", "sampler" }) {
            ImpulseRig rig(48000.0);
            auto sine = std::make_shared<SampleData>();
            sine->audio.setSize(1, 200000);
            for (int i = 0; i < 200000; ++i)
                sine->audio.setSample(0, i, (float) std::sin(juce::MathConstants<double>::twoPi * 440.0 * i / 48000.0));
            sine->sampleRate = 48000.0;
            rig.impulse = sine;
            auto& s = rig.session;
            s.run("channel.setInstrument", makeArgs({ { "channel", rig.channel }, { "instrument", type } }));
            const auto device = s.project().findChannel(rig.channel)->instrument.id;
            if (type == "synth")
                s.run("device.set", makeArgs({ { "device", device }, { "params", makeArgs({ { "osc1Wave", "Sine" }, { "osc2Wave", "Sine" }, { "osc2Detune", 0 }, { "unison", 1 }, { "cutoff", 18000 }, { "envAmount", 0 }, { "sustain", 1 } }) } }));
            else if (type == "fm")
                s.run("device.set", makeArgs({ { "device", device }, { "params", makeArgs({ { "amountB", 0 }, { "amountC", 0 }, { "spread", 0 }, { "sustain", 1 } }) } }));
            else
                s.run("channel.set", makeArgs({ { "channel", rig.channel }, { "sample", "C:/sine.wav" } }));
            const int key = type == "sampler" ? 60 : 69; // both sound at 440 Hz
            s.addNote(rig.pattern, rig.channel, 0, key, 3840);
            const auto dominant = [&](double hz, const juce::String& what) {
                rig.engine.setProject(s.project());
                rig.engine.seek(0);
                rig.engine.play();
                juce::AudioBuffer<float> b(2, 24000);
                rig.engine.process(b.getArrayOfWritePointers(), 2, 24000);
                const float there = levelAt(b, 8000, 14400, hz, 48000.0), elsewhere = levelAt(b, 8000, 14400, hz * std::pow(2.0, 1.0 / 12.0), 48000.0);
                expect(there > 0.05f && there > elsewhere * 20.0f, type + ", " + what + ": " + juce::String(there) + " / " + juce::String(elsewhere));
            };
            rig.update();
            dominant(440.0, "no change");
            s.run("channel.set", makeArgs({ { "channel", rig.channel }, { "pitch", 12.0 } }));
            dominant(880.0, "an octave up");
            s.run("channel.set", makeArgs({ { "channel", rig.channel }, { "pitch", -5.0 } }));
            dominant(440.0 * std::pow(2.0, -5.0 / 12.0), "five semitones down");
            rig.engine.midiChannel = rig.channel;
            rig.engine.midiBend = 2.0f;
            dominant(440.0 * std::pow(2.0, -3.0 / 12.0), "with the wheel");
            rig.engine.midiChannel = 0;
            dominant(440.0 * std::pow(2.0, -5.0 / 12.0), "the wheel of another channel");

            const auto curve = s.run("automation.add", makeArgs({ { "target", rig.channel }, { "param", "pitch" } })).id();
            s.run("automation.set", makeArgs({ { "automation", curve }, { "points", juce::Array<juce::var> { makeArgs({ { "tick", 0 }, { "value", pitchSpec().normalise(7.0f) } }) } } }));
            s.addClip("pattern", rig.pattern, s.track(), 0, 3840);
            s.addClip("automation", curve, s.track(1), 0, 3840);
            rig.update(true);
            dominant(440.0 * std::pow(2.0, 7.0 / 12.0), "automated");
        }

        testCutGroups();

        beginTest("The sampler loops without clicks, ends its notes and stops at the end marker");
        {
            auto sine = std::make_shared<SampleData>(); // a tone that does not fit the loop, so that a bare jump would click
            sine->audio.setSize(1, 9601);
            for (int i = 0; i < 9601; ++i)
                sine->audio.setSample(0, i, (float) std::sin(juce::MathConstants<double>::twoPi * 333.3 * i / rate));
            sine->sampleRate = rate;
            const auto play = [&](std::vector<std::pair<int, float>> changes, int offBlock) {
                auto player = createInstrument("sampler");
                player->prepare(rate);
                auto params = findDeviceType("sampler")->defaults();
                for (const auto& [index, value] : changes)
                    params[(size_t) index] = value;
                juce::AudioBuffer<float> audio(2, maxBlockSize * 200), block(2, maxBlockSize);
                for (int b = 0; b < 200; ++b) {
                    block.clear();
                    const NoteEvent event { 0, b == 0, 60, 1.0f, 1 };
                    player->process(block, maxBlockSize, b == 0 || b == offBlock ? std::span(&event, 1) : std::span<const NoteEvent>(), { params, sine.get(), 120.0, 0.0, true });
                    audio.copyFrom(0, b * maxBlockSize, block, 0, 0, maxBlockSize);
                }
                return audio;
            };
            const auto steepest = [](const juce::AudioBuffer<float>& a, int from, int to) {
                float most = 0.0f;
                for (int i = from + 1; i < to; ++i)
                    most = std::max(most, std::abs(a.getSample(0, i) - a.getSample(0, i - 1)));
                return most;
            };
            const float natural = (float) (juce::MathConstants<double>::twoPi * 333.3 / rate);
            const int off = 150 * maxBlockSize, length = 200 * maxBlockSize;
            for (const float mode : { 1.0f, 2.0f })
                for (const float reverse : { 0.0f, 1.0f }) {
                    const auto audio = play({ { sampler::loop, mode }, { sampler::end, 0.9f }, { sampler::reverse, reverse } }, 150);
                    const auto name = juce::String(mode) + " " + juce::String(reverse);
                    expect(audio.getMagnitude(0, off - 2000, 2000) > 0.6f, "still sounds long after the sample's length " + name);
                    expect(steepest(audio, 10, off) < natural * 1.6f, "no click " + name + " " + juce::String(steepest(audio, 10, off) / natural));
                    expect(audio.getMagnitude(0, length - 4000, 4000) == 0.0f, "ends with its note, although one-shot is on " + name);
                }
            const auto bare = play({ { sampler::loop, 1.0f }, { sampler::loopFade, 0.0f }, { sampler::end, 0.9f } }, 150);
            expect(steepest(bare, 10, off) > natural * 1.6f, "the test can tell a click");
            const auto cut = play({ { sampler::end, 0.5f } }, 150);
            expect(cut.getMagnitude(0, 4000, 700) > 0.9f && cut.getMagnitude(0, 4801, length - 4801) == 0.0f, "stops at the end marker");
            expect(steepest(cut, 10, length) < natural * 1.6f, "without a click");
            for (const auto& extreme : { std::pair { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 1.0f, 0.0f } }) // markers in the wrong order
                for (const float mode : { 0.0f, 1.0f, 2.0f })
                    expect(steepest(play({ { sampler::start, extreme.first }, { sampler::end, extreme.second }, { sampler::loopStart, 1.0f }, { sampler::loop, mode } }, 150), 0, length) < 2.0f);
        }

        beginTest("The slicer finds hits and plays them one by one");
        {
            constexpr double rate = 48000.0;
            auto loop = std::make_shared<SampleData>();
            loop->sampleRate = rate;
            loop->audio.setSize(1, 96000); // 2 s: four beats at 120 BPM
            loop->audio.clear();
            juce::Random random(9);
            const std::vector<int> hits { 0, 24000, 36000, 48000, 72000 };
            for (size_t h = 0; h < hits.size(); ++h)
                for (int i = 0; i < 9000; ++i)
                    loop->audio.addSample(0, hits[h] + i, (0.3f + 0.1f * (float) h) * std::exp(-(float) i / 1500.0f) * (random.nextFloat() * 2.0f - 1.0f));
            loop->onsets = findOnsets(loop->audio, rate);
            auto params = findDeviceType("slicer")->defaults();
            auto slices = slicesFor(*loop, params);
            expectEquals(slices.count, 5);
            for (int i = 0; i < std::min(5, slices.count); ++i)
                expect(std::abs(slices.starts[(size_t) i] - hits[(size_t) i]) < 120, "slice " + juce::String(i) + " at " + juce::String(slices.starts[(size_t) i]));
            params[slicer::mode] = 1.0f;
            params[slicer::parts] = 8.0f;
            slices = slicesFor(*loop, params);
            expect(slices.count == 8 && slices.starts[3] == 36000 && slices.starts[8] == 96000);

            const auto slicerDevice = createInstrument("slicer");
            slicerDevice->prepare(rate);
            ProcessContext context { params, loop.get() };
            const auto play = [&](int key) {
                juce::AudioBuffer<float> out(2, 12000);
                out.clear();
                const NoteEvent on { 0, true, key, 1.0f, 1 };
                slicerDevice->process(out, 12000, { &on, 1 }, context);
                slicerDevice->stopNotes(true);
                return out;
            };
            const auto third = play(firstSliceKey + 3);
            for (int i = 100; i < 9000; i += 700)
                expectWithinAbsoluteError(third.getSample(0, i), loop->audio.getSample(0, 36000 + i), 1.0e-4f);
            expectEquals(play(firstSliceKey - 1).getMagnitude(0, 12000), 0.0f);
            expectEquals(play(firstSliceKey + 8).getMagnitude(0, 12000), 0.0f);
        }

        beginTest("Equalizer bands reach their gain");
        expectWithinAbsoluteError(gainDb("eq", {}, 1000), 0.0f, 0.01f);
        expectWithinAbsoluteError(gainDb("eq", { { eq::midFreq, 1000.0f }, { eq::midGain, 9.0f } }, 1000), 9.0f, 0.1f);
        expectWithinAbsoluteError(gainDb("eq", { { eq::lowFreq, 300.0f }, { eq::lowGain, -12.0f } }, 40), -12.0f, 0.5f);
        expectWithinAbsoluteError(gainDb("eq", { { eq::highFreq, 4000.0f }, { eq::highGain, 6.0f } }, 16000), 6.0f, 0.5f);
        expect(gainDb("eq", { { eq::lowCut, 1000.0f } }, 100) < -35.0f);

        beginTest("The filter attenuates beyond its cutoff");
        expect(gainDb("filter", { { filter::cutoff, 500.0f }, { filter::resonance, 0.2f } }, 8000) < -40.0f);
        expect(std::abs(gainDb("filter", { { filter::cutoff, 8000.0f }, { filter::resonance, 0.2f } }, 100)) < 1.0f);

        beginTest("The compressor follows its ratio");
        // -10 dB in, threshold -30 dB, ratio 4: 20 dB over becomes 5 dB over. Ripple of the detector allows some slack.
        expectWithinAbsoluteError(gainDb("compressor", { { compressor::threshold, -30.0f }, { compressor::ratio, 4.0f }, { compressor::attack, 0.1f }, { compressor::release, 500.0f } },
                                         1000, dbToGain(-10)), -15.0f, 0.7f);
        expectWithinAbsoluteError(gainDb("compressor", { { compressor::threshold, -20.0f } }, 1000, dbToGain(-40)), 0.0f, 0.05f);

        beginTest("The compressor and the limiter report how much they turn down");
        for (const auto& [name, expected] : { std::pair<const char*, float> { "compressor", 12.0f }, { "limiter", 6.0f } }) {
            auto effect = createEffect(name);
            effect->prepare(rate);
            auto params = findDeviceType(name)->defaults();
            if (juce::String(name) == "compressor") {
                params[compressor::threshold] = -16;
                params[compressor::ratio] = 4;
                params[compressor::attack] = 0.1f;
                params[compressor::mix] = 1;
            } else {
                params[limiter::gain] = 6;
                params[limiter::ceiling] = 0;
            }
            juce::AudioBuffer<float> block(2, maxBlockSize);
            for (int i = 0; i < 200; ++i) {
                for (int c = 0; c < 2; ++c)
                    juce::FloatVectorOperations::fill(block.getWritePointer(c), 1.0f, maxBlockSize);
                effect->process(block, maxBlockSize, { params, nullptr, 120.0, 0.0, true });
                if (i == 100)
                    effect->reductionMeter()->take(); // settled
            }
            expectWithinAbsoluteError(effect->reductionMeter()->take(), expected, 0.1f, name);
            expectEquals(effect->reductionMeter()->take(), 0.0f);
        }
        expect(createEffect("reverb")->reductionMeter() == nullptr);

        beginTest("Broken samples are noticed wherever they are");
        {
            juce::AudioBuffer<float> block(2, maxBlockSize);
            block.clear();
            block.setSample(0, 3, 4.0f);
            expect(isFinite(block, maxBlockSize));
            for (const float broken : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
                for (int at : { 0, 1, 77, maxBlockSize - 1 }) {
                    block.setSample(1, at, broken);
                    expect(! isFinite(block, maxBlockSize));
                    block.setSample(1, at, 0.0f);
                }
        }

        beginTest("The limiter never exceeds its ceiling");
        {
            const auto out = process("limiter", { { limiter::gain, 18.0f }, { limiter::ceiling, -1.0f } }, 200, 0.9f);
            expect(out.getMagnitude(0, 48000) <= dbToGain(-1.0f) + 1.0e-5f);
            expect(out.getMagnitude(24000, 24000) > dbToGain(-1.5f));
        }

        beginTest("The delay repeats on the beat");
        {
            const auto out = process("delay", { { delay::division, 5.0f }, { delay::pingPong, 0.0f }, { delay::highCut, 20000.0f }, { delay::mix, 1.0f } }, 0, 1.0f, 60000);
            int peak = 1;
            for (int i = 1; i < 40000; ++i)
                if (std::abs(out.getSample(0, i)) > std::abs(out.getSample(0, peak)))
                    peak = i;
            expectWithinAbsoluteError(peak, 24000, 2, "a quarter note at 120 BPM");
        }

        beginTest("The reverb rings and fades");
        {
            const auto out = process("reverb", { { reverb::mix, 1.0f } }, 0, 1.0f, 144000);
            const float early = out.getRMSLevel(0, 2000, 6000), late = out.getRMSLevel(0, 130000, 10000);
            expect(early > 1.0e-4f && late < early * 0.05f, juce::String(early) + " " + juce::String(late));
        }

        beginTest("The stereo tool changes the width, mono bass and sides");
        {
            const auto run = [&](std::initializer_list<std::pair<int, float>> values, double hz) { // the sound is on the left only
                auto effect = createEffect("stereo");
                effect->prepare(rate);
                auto params = findDeviceType("stereo")->defaults();
                for (const auto& [index, value] : values)
                    params[(size_t) index] = value;
                juce::AudioBuffer<float> audio(2, 48000), block(2, maxBlockSize);
                for (int at = 0; at + maxBlockSize <= 48000; at += maxBlockSize) {
                    for (int i = 0; i < maxBlockSize; ++i) {
                        block.setSample(0, i, (float) std::sin(juce::MathConstants<double>::twoPi * hz * (at + i) / rate));
                        block.setSample(1, i, 0.0f);
                    }
                    effect->process(block, maxBlockSize, { params, nullptr, 120.0, 0.0, true });
                    for (int c = 0; c < 2; ++c)
                        audio.copyFrom(c, at, block, c, 0, maxBlockSize);
                }
                return std::make_pair(levelAt(audio, 20000, 20000, hz, rate, 0), levelAt(audio, 20000, 20000, hz, rate, 1));
            };
            const auto same = [&](std::pair<float, float> got, float left, float right, const char* what) {
                expectWithinAbsoluteError(got.first, left, 0.02f, what);
                expectWithinAbsoluteError(got.second, right, 0.02f, what);
            };
            same(run({}, 1000), 1.0f, 0.0f, "unchanged");
            same(run({ { stereo::width, 0.0f } }, 1000), 0.5f, 0.5f, "mono");
            same(run({ { stereo::swap, 1.0f } }, 1000), 0.0f, 1.0f, "swapped");
            same(run({ { stereo::monoBelow, 300.0f } }, 40), 0.5f, 0.5f, "bass in the middle");
            same(run({ { stereo::monoBelow, 100.0f } }, 5000), 1.0f, 0.0f, "treble stays");
            same(run({ { stereo::gain, -6.0f } }, 1000), 0.501f, 0.0f, "quieter");
        }

        beginTest("The phaser cancels where its stages turn the sound around");
        {
            // Four stages turn the phase by half a cycle where each turns it by 45 degrees
            const float notch = 1000.0f * std::tan(juce::MathConstants<float>::pi / 8.0f);
            const std::map<int, float> still { { phaser::depth, 0.0f }, { phaser::centre, 1000.0f }, { phaser::stages, 0.0f }, { phaser::feedback, 0.0f }, { phaser::mix, 1.0f } };
            const auto level = [&](double hz) { return levelAt(process("phaser", still, hz, 0.5f), 20000, 20000, hz, rate); };
            expect(level(notch) < 0.02f, juce::String(level(notch)));
            expect(level(40.0) > 0.45f && level(1000.0) > 0.45f && level(15000.0) > 0.4f);
        }

        beginTest("Lo-Fi rounds to steps and holds samples");
        {
            const auto rounded = process("lofi", { { lofi::bits, 3.0f }, { lofi::rate, 48000.0f } }, 100.0, 1.0f);
            bool onSteps = true;
            for (int i = 1000; i < 5000; ++i)
                onSteps = onSteps && std::abs(rounded.getSample(0, i) * 4.0f - std::round(rounded.getSample(0, i) * 4.0f)) < 1.0e-4f;
            expect(onSteps);
            const auto held = process("lofi", { { lofi::bits, 16.0f }, { lofi::rate, 4800.0f } }, 100.0, 1.0f);
            int changes = 0;
            for (int i = 10001; i <= 20000; ++i)
                changes += ! juce::exactlyEqual(held.getSample(0, i), held.getSample(0, i - 1));
            expect(changes > 950 && changes < 1010, juce::String(changes) + " new values in 10000 samples");
        }

        beginTest("The gate lets loud sound through and silences quiet sound");
        {
            const std::map<int, float> settings { { gate::threshold, -30.0f }, { gate::range, 60.0f } };
            expectWithinAbsoluteError(process("gate", settings, 500.0, 0.1f).getRMSLevel(0, 24000, 9600), 0.1f * 0.7071f, 0.002f);
            expect(process("gate", settings, 500.0, 0.01f).getRMSLevel(0, 40000, 7000) < 0.01f * 0.7071f * 0.003f);
        }

        beginTest("Every effect stays finite and silent for silence, at extreme settings");
        for (const auto& type : deviceTypes()) {
            if (type.kind != DeviceType::Kind::effect)
                continue;
            for (const float position : { 0.0f, 0.5f, 1.0f }) {
                std::map<int, float> values;
                for (size_t i = 0; i < type.params.size(); ++i)
                    values[(int) i] = type.params[i].denormalise(position);
                expect(std::isfinite(process(type.id, values, 997, 1.0f).getMagnitude(0, 48000)), type.id);
                expect(process(type.id, values, 0, 0.0f).getMagnitude(0, 48000) < 1.0e-6f, type.id + " silence");
            }
        }
    }
};
static DeviceTests deviceTests;

struct RenderTests : juce::UnitTest {
    RenderTests() : UnitTest("Rendering", "Render") {}

    void testReport() {
        beginTest("The report finds clipping, silence, empty patterns and basses that collide");
        SampleLibrary library;
        const auto compose = [](test::Session& s, const char* script) {
            s.store.reset(createEmptyProject());
            const auto outcome = CommandScript::run(s.store, juce::JSON::parse(script), "Compose");
            return outcome.status;
        };
        const auto has = [](const juce::var& list, const char* text) {
            for (int i = 0; i < list.size(); ++i)
                if (list[i].toString().contains(text))
                    return true;
            return false;
        };
        test::Session s;
        auto status = compose(s, R"([
            ["project.set", { "bpm": 120, "key": "D", "scale": "Phrygian dominant" }],
            ["mixer.add", { "name": "Keys" }, "keys"], ["mixer.add", { "name": "Quiet", "volume": 0 }, "quiet"],
            ["channel.add", { "instrument": "synth", "name": "Pad", "volume": 0.4, "mixerTrack": "$keys" }, "pad"],
            ["channel.add", { "instrument": "synth", "name": "Lost", "mixerTrack": "$quiet" }, "lost"],
            ["pattern.write", { "name": "Chords", "parts": [{ "channel": "$pad", "notes": "D5+F#5+A5:14 r:2 | Eb5+G5+E5:14 r:2" }, { "channel": "$lost", "notes": "D5" }] }, "a"],
            ["clips.place", { "rows": [{ "source": "$a", "track": "$track1", "bars": "1-2 5-6" }, { "source": "$pattern", "track": "$track2", "bars": "1" }] }],
            ["marker.add", { "bar": 1, "name": "A" }], ["marker.add", { "bar": 5, "name": "B" }] ])");
        expect(status.wasOk(), status.getErrorMessage());
        auto report = ProjectReport::check(s.project(), library);
        const auto text = ProjectReport::toText(report);
        expect((bool) report["ok"] && report["errors"].size() == 0, text);
        expect(has(report["warnings"], "Silence from bar") && has(report["warnings"], "is empty but plays") && has(report["warnings"], "'Quiet'"), text);
        expect(report["sections"].size() == 2 && std::abs((double) report["sections"][0]["lufs"] - (double) report["sections"][1]["lufs"]) < 0.7, text);
        expect(report["arrangement"]["outsideScale"].toString().contains("E5 x2"), text);
        expectEquals((int) report["arrangement"]["differentBars"], 2);
        expect(juce::JSON::parse(text)["mix"]["lufs"] == report["mix"]["lufs"], "the text is JSON");
        const auto overview = ProjectReport::summary(s.project());
        expect(overview["scale"] == juce::var("D Phrygian dominant") && overview["tracks"][0]["clips"][1] == juce::var("Chords: 5-6") && (int) overview["patterns"][1]["notes"]["Pad"] == 6);
        expect(ProjectReport::notes(s.project(), s.project().patterns[1])["parts"][0]["notes"].size() == 6);

        // The loudness of a sine is known: 997 Hz at full scale on both sides is 0 LUFS
        status = compose(s, R"([ ["channel.add", { "instrument": "synth", "volume": 1, "params": { "osc1Wave": "Sine", "oscMix": 0, "cutoff": 20000, "attack": 1, "sustain": 1 } }, "x"],
            ["mixer.set", { "track": "$master", "volume": 0.5 }],
            ["pattern.write", { "parts": [{ "channel": "$x", "notes": "B6:64@1" }] }, "a"], ["clips.place", { "rows": [{ "source": "$a", "track": "$track1", "bars": "1-4" }] }] ])");
        expect(status.wasOk(), status.getErrorMessage());
        report = ProjectReport::check(s.project(), library);
        expectWithinAbsoluteError((double) report["mix"]["lufs"], (double) report["mix"]["peakDb"], 0.4);
        expect((double) report["bands"][3] > -0.1, "987.8 Hz is in the fourth band");

        status = compose(s, R"([ ["mixer.add", { "name": "One" }, "one"], ["mixer.add", { "name": "Two" }, "two"],
            ["channel.add", { "instrument": "synth", "name": "Sub", "mixerTrack": "$one", "volume": 1.4, "params": { "osc1Wave": "Sine", "oscMix": 0, "gain": 12 } }, "a"],
            ["channel.add", { "instrument": "synth", "name": "Bass", "mixerTrack": "$two", "volume": 1.4, "params": { "osc1Wave": "Sine", "oscMix": 0, "gain": 12 } }, "b"],
            ["pattern.write", { "parts": [{ "channel": "$a", "notes": "D2:32" }, { "channel": "$b", "notes": "D2:32" }] }, "p"],
            ["clips.place", { "rows": [{ "source": "$p", "track": "$track1", "bars": "1-2" }, { "source": "$p", "track": "$track2", "bars": "2" }] }] ])");
        expect(status.wasOk(), status.getErrorMessage());
        report = ProjectReport::check(s.project(), library);
        expect(! (bool) report["ok"] && has(report["errors"], "clips"), "clipping is an error");
        expect(has(report["warnings"], "One + Two compete") && has(report["warnings"], "plays twice"), ProjectReport::toText(report));

        // Both far below the bass of another track: nobody hears them compete
        status = compose(s, R"([ ["mixer.add", { "name": "One", "volume": 0.02 }, "one"], ["mixer.add", { "name": "Two", "volume": 0.02 }, "two"], ["mixer.add", { "name": "Loud" }, "loud"],
            ["channel.add", { "instrument": "synth", "mixerTrack": "$one", "params": { "osc1Wave": "Sine", "oscMix": 0 } }, "a"],
            ["channel.add", { "instrument": "synth", "mixerTrack": "$two", "params": { "osc1Wave": "Sine", "oscMix": 0 } }, "b"],
            ["channel.add", { "instrument": "synth", "mixerTrack": "$loud", "params": { "osc1Wave": "Sine", "oscMix": 0 } }, "c"],
            ["pattern.write", { "parts": [{ "channel": "$a", "notes": "D2:32" }, { "channel": "$b", "notes": "D2:32" }, { "channel": "$c", "notes": "D2:32" }] }, "p"],
            ["clips.place", { "rows": [{ "source": "$p", "track": "$track1", "bars": "1-2" }] }] ])");
        expect(status.wasOk(), status.getErrorMessage());
        report = ProjectReport::check(s.project(), library);
        expect(! has(report["warnings"], "compete"), ProjectReport::toText(report));

        s.store.reset(createEmptyProject());
        expect(has(ProjectReport::check(s.project(), library)["errors"], "playlist is empty"));
    }

    void runTest() override {
        test::TemporaryFolder dir;
        SampleLibrary library;
        test::Session s;
        for (int step = 0; step < 16; step += 4)
            s.run("step.set", makeArgs({ { "pattern", s.pattern() }, { "channel", s.channel(0) }, { "step", step }, { "on", true } }));
        s.addNote(s.pattern(), s.channel(4), 0, 60, 3840);
        s.addClip("pattern", s.pattern(), s.track(), 0, 7680);

        beginTest("Exports are readable and hold the same audio in every format");
        juce::AudioBuffer<float> reference;
        for (const auto format : AudioExport::availableFormats()) {
            ExportOptions options;
            options.format = format;
            AudioExport exporter(s.project(), options, dir.file("mix " + juce::String((int) format)), library);
            float last = 0;
            const auto result = exporter.run([&](float p) { last = p; return true; });
            expect(result.wasOk(), AudioExport::nameFor(format) + ": " + result.getErrorMessage());
            expect(last >= 1.0f);
            const auto audio = library.getNow(exporter.files()[0].getFullPathName());
            expect(audio != nullptr, AudioExport::nameFor(format));
            if (audio == nullptr)
                continue;
            expect(audio->sampleRate == 44100.0 && audio->audio.getNumChannels() == 2);
            expect(audio->length() >= 4 * 44100 && audio->length() < 13 * 44100, juce::String(audio->length()));
            if (reference.getNumSamples() == 0)
                reference = audio->audio;
            expect(reference.getMagnitude(0, 40000) > 0.1f);
            expectWithinAbsoluteError(audio->audio.getRMSLevel(0, 0, 150000), reference.getRMSLevel(0, 0, 150000), 0.003f, AudioExport::nameFor(format));
        }

        beginTest("Stems add up to the mix");
        {
            ExportOptions options;
            options.format = ExportOptions::Format::wav32;
            options.stems = true;
            AudioExport stems(s.project(), options, dir.file("song"), library);
            expect(stems.run(nullptr).wasOk());
            expect(stems.files().size() >= 3);
            juce::AudioBuffer<float> sum(2, 100000);
            sum.clear();
            SamplePtr master;
            for (const auto& f : stems.files()) {
                const auto audio = library.getNow(f.getFullPathName());
                if (f.getFileName().contains("Master"))
                    master = audio;
                else if (audio != nullptr)
                    for (int c = 0; c < 2; ++c)
                        sum.addFrom(c, 0, audio->audio, c, 0, 100000);
            }
            expect(master != nullptr);
            if (master != nullptr) {
                sum.addFrom(0, 0, master->audio, 0, 0, 100000, -1.0f);
                expect(sum.getMagnitude(0, 0, 100000) < 1.0e-4f, juce::String(sum.getMagnitude(0, 0, 100000)));
            }
        }

        testReport();

        beginTest("Rendering is repeatable and can be cancelled");
        {
            const auto a = OfflineRenderer(s.project(), {}, library).renderToBuffer(), b = OfflineRenderer(s.project(), {}, library).renderToBuffer();
            expectEquals(a.getNumSamples(), b.getNumSamples());
            bool same = true;
            for (int i = 0; i < std::min(a.getNumSamples(), b.getNumSamples()); ++i)
                same &= a.getSample(0, i) == b.getSample(0, i);
            expect(same);
            AudioExport cancelled(s.project(), {}, dir.file("cancelled"), library);
            expect(cancelled.run([](float) { return false; }).failed());
            expect(! dir.file("cancelled.wav").exists());
            expect(OfflineRenderer(createDefaultProject(), {}, library).run(nullptr, {}, nullptr).failed(), "empty song");
        }
    }
};
static RenderTests renderTests;

struct RealtimeTests : juce::UnitTest {
    RealtimeTests() : UnitTest("Real-time safety", "Realtime") {}

    void runTest() override {
        test::Session s;
        SampleLibrary library;
        for (int i = 0; i < 64; ++i)
            s.addNote(s.pattern(), s.channel(i % 5), i * 61, 36 + i % 48, 300);
        size_t track = 1;
        for (const auto& type : deviceTypes())
            if (type.kind == DeviceType::Kind::effect)
                s.run("effect.add", makeArgs({ { "track", s.project().mixer[1 + track++ % 6].id }, { "type", type.id } }));
        s.addClip("pattern", s.pattern(), s.track(), 0, 7680);
        const auto sample = s.run("sample.add", makeArgs({ { "path", "factory:Nature/Ocean Wave.wav" } })).id();
        s.addClip("audio", sample, s.track(1), 0, 7680);
        const auto a = s.run("automation.add", makeArgs({ { "target", s.project().channels[4].instrument.id }, { "param", "cutoff" } })).id();
        s.addClip("automation", a, s.track(2), 0, 7680);

        Engine engine([&](const juce::String& p, const SampleVariant& v) { return library.getNow(p, v); });
        engine.prepare(44100.0);
        PlaybackSettings playback;
        playback.songMode = playback.metronome = true;
        engine.setProject(s.project());
        engine.setPlayback(playback);
        juce::AudioBuffer<float> b(2, 512);
        const auto processSafely = [&](int blocks) {
            realtimeSection = true;
            for (int i = 0; i < blocks; ++i)
                engine.process(b.getArrayOfWritePointers(), 2, 512);
            realtimeSection = false;
        };

        beginTest("The allocation counter works");
        realtimeSection = true;
        delete new int(1);
        realtimeSection = false;
        expectEquals(realtimeAllocations.load(), 2);

        beginTest("The audio callback never allocates or frees");
        realtimeAllocations = 0;
        engine.play();
        processSafely(200);
        for (int i = 0; i < 100; ++i) { // edits, notes and transport changes while playing
            s.run("channel.set", makeArgs({ { "channel", s.channel(i % 5) }, { "volume", (i % 10) * 0.1 } }));
            if (i % 7 == 0) s.addNote(s.pattern(), s.channel(4), i * 10, 60);
            if (i % 13 == 0) engine.seek(i * 40);
            if (i % 29 == 0) engine.panic();
            engine.playNote({ s.channel(4), 60 + i % 12, 0.8f, i % 2 == 0 });
            engine.setProject(s.project());
            processSafely(3);
        }
        engine.stop();
        processSafely(20);
        expectEquals(realtimeAllocations.load(), 0);

        beginTest("Plans can be exchanged while another thread renders");
        {
            std::atomic<bool> run { true };
            std::atomic<int> blocks { 0 };
            std::thread audio([&] {
                juce::AudioBuffer<float> out(2, 256);
                while (run) {
                    engine.process(out.getArrayOfWritePointers(), 2, 256);
                    ++blocks;
                }
            });
            engine.play();
            for (int i = 0; i < 1500; ++i) {
                if (i % 40 == 0 && s.project().channels.size() < 12)
                    s.run("channel.add", makeArgs({ { "instrument", "synth" } }));
                else if (i % 40 == 20)
                    s.run("channel.remove", makeArgs({ { "channel", s.project().channels.back().id } }));
                else
                    s.run("project.set", makeArgs({ { "bpm", 60 + i % 200 } }));
                engine.setProject(s.project());
            }
            engine.stop();
            run = false;
            audio.join();
            expect(blocks > 100, juce::String(blocks.load()));
        }

        beginTest("Rendering is much faster than real time");
        {
            engine.setProject(s.project());
            engine.play();
            const auto start = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 861; ++i) // ten seconds
                engine.process(b.getArrayOfWritePointers(), 2, 512);
            const auto ms = juce::Time::getMillisecondCounterHiRes() - start;
            logMessage("10 s of a busy project rendered in " + juce::String(ms, 0) + " ms");
#ifndef __SANITIZE_ADDRESS__ // which slows it down many times
            expect(ms < 5000.0);
#endif
        }
    }
};
static RealtimeTests realtimeTests;
