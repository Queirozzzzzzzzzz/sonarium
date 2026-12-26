#include "TestSupport.h"

#include "ai/ProjectReport.h"
#include "app/Session.h"
#include "project/ProjectFile.h"
#include "vocals/Phonemes.h"
#include "vocals/VocalRenderer.h"

#include <juce_audio_formats/juce_audio_formats.h>

using namespace sonarium;
using juce::String;
using juce::var;

static var list(std::initializer_list<var> items) { return juce::Array<var>(items); }

/** A project at 120 BPM with one vocal track and two phrases. */
struct Song : test::Session {
    Id vocal = 0, first = 0, second = 0;
    explicit Song(const char* engine = "soulx") {
        store.reset(createEmptyProject());
        vocal = run("vocal.addTrack", makeArgs({ { "name", "Voice" }, { "engine", engine } })).id();
        const auto out = run("vocal.write", makeArgs({ { "vocal", vocal }, { "phrases", list({
            makeArgs({ { "bar", 1 }, { "text", "Pha-raoh's le-ga-cy," }, { "notes", "A4:4 Bb4 A4 G4 F4" } }),
            makeArgs({ { "bar", 3 }, { "text", "gold in my veins" }, { "notes", "A4:4 G4 F4 D4:8" } }) }) } })).output;
        first = out["ids"][0];
        second = out["ids"][1];
    }
    const VocalTrack& track() const { return project().vocals.front(); }
};

/** Stands in for the second process: files of the right form, made from sine tones. */
struct MadeUpEngine {
    int jobs = 0, requests = 0, stopAfter = 1000000;
    Generation::Outcome ending = Generation::Outcome::done;
    juce::StringArray backends;
    juce::String score; // of the last sung line

    Generation::Result operator()(const GenerationJob& job, const std::function<void(int)>& finished, const std::function<bool()>& cancelled) {
        ++jobs;
        backends.add(job.backend);
        for (size_t i = 0; i < job.requests.size(); ++i) {
            if (cancelled())
                return { Generation::Outcome::cancelled, "Cancelled" };
            if (requests >= stopAfter)
                return { ending, "Made-up trouble" };
            ++requests;
            const auto& r = job.requests[i];
            for (const auto& [name, value] : r.options)
                if (name == "target_metadata_file")
                    score = juce::File(value).loadFileAsString();
            const auto words = juce::StringArray::fromTokens(r.text, " ", {});
            juce::Array<var> times;
            for (int w = 0; w < words.size(); ++w)
                times.add(list({ words[w], 0.1 + 0.3 * w, 0.35 + 0.3 * w }));
            juce::AudioBuffer<float> audio(1, 24000 * 4);
            for (int s = 0; s < audio.getNumSamples(); ++s)
                audio.setSample(0, s, 0.3f * std::sin((float) s * 0.04f));
            r.target.getParentDirectory().createDirectory();
            r.target.deleteFile();
            {
                std::unique_ptr<juce::OutputStream> stream(r.target.createOutputStream());
                juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions {}.withSampleRate(24000).withNumChannels(1).withBitsPerSample(16))->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
            }
            r.target.withFileExtension("json").replaceWithText(juce::JSON::toString(makeArgs({ { "words", times }, { "workSeconds", 0.01 } })));
            finished((int) i);
        }
        return {};
    }
};

/** Pretends that everything is installed: sparse files of the right size, without content. */
static void removeMadeUpFiles() {
    const auto folder = Catalogue::folder();
    jassert(folder.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)));
    if (folder.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory))) // whatever happens, not the user's files
        folder.deleteRecursively();
}

static void installMadeUpFiles() {
    for (const auto& p : Catalogue::packs()) {
        if (p.id == "cuda" || p.id == "soulx-f16")
            continue;
        if (p.isRuntime()) {
            const auto folder = Catalogue::folder().getChildFile("runtime").getChildFile(p.folder);
            folder.getChildFile("libs").createDirectory();
            folder.getChildFile("libs/audiocpp.dll").replaceWithText("not a library");
            folder.getChildFile("installed.txt").replaceWithText(p.files.back().sha256);
        } else {
            const auto file = Catalogue::model(p);
            file.getParentDirectory().createDirectory();
            file.deleteFile();
            juce::FileOutputStream out(file);
            out.setPosition(p.bytes() - 1);
            out.writeByte(0);
        }
    }
}

/** Tests must not depend on how much memory happens to be free. */
static const Hardware notebook { "CPU", 8, (juce::int64) 16e9, (juce::int64) 8e9, "Iris", false, true, (juce::int64) 7e9 };

static VocalRenderer::Status finish(VocalRenderer& r) {
    for (int i = 0; i < 2000 && ! r.status().finished; ++i)
        juce::Thread::sleep(5);
    return r.status();
}

struct VocalTests : juce::UnitTest {
    VocalTests() : UnitTest("Vocals", "Vocals") {}

    void testWords() {
        beginTest("Words are found in the dictionary and divided into syllables");
        const auto said = [](const char* word) { return Phonemes::lookUp(word).joinIntoString(" "); };
        expectEquals(said("legacy,"), String("L EH1 G AH0 S IY0"));
        expectEquals(said("Zebra"), String("Z IY1 B R AH0"));
        expectEquals(said("PHARAOH'S"), String("F EH1 R OW0 Z"));
        expectEquals(said("a"), String("AH0"));
        expectEquals(said("runnin'"), String("R AH1 N IH0 N"));
        expectEquals(said("sarcophagus's"), said("sarcophagus") + " IH0 Z");
        expect(said("xqzv").isEmpty() && said("").isEmpty() && said("42").isEmpty(), "what nobody knows is not guessed");
        const auto parts = [](const char* word) {
            juce::StringArray result;
            for (const auto& s : Phonemes::syllables(Phonemes::lookUp(word)))
                result.add(s.joinIntoString(" "));
            return result.joinIntoString(" | ");
        };
        expectEquals(parts("whisper"), String("W IH1 S | P ER0"));
        expectEquals(parts("eternal"), String("IH0 | T ER1 | N AH0 L"));
        expectEquals(parts("strong"), said("strong"));
        expect(Phonemes::parse("F EH1 R OW0").size() == 4 && Phonemes::parse("F XX R").isEmpty() && Phonemes::parse("F EH R").isEmpty() && Phonemes::parse("F R").isEmpty());
        expectEquals(Phonemes::splitSpelling("pyramid", 3).joinIntoString("-"), String("py-ra-mid"));
        for (int n = 1; n < 9; ++n) {
            const auto split = Phonemes::splitSpelling("fire", n);
            expect(split.size() == n && split.joinIntoString("") == "fire");
        }
    }

    void testCommands() {
        beginTest("Phrases are written, changed and undone");
        Song s;
        expect(s.first != 0 && s.second != 0);
        const auto& phrase = *s.project().findPhrase(s.first);
        expectEquals(phrase.text(), String("Pha-raoh's le-ga-cy,"));
        expect(phrase.syllables.size() == 5 && phrase.syllables[1].joined && ! phrase.syllables[2].joined && phrase.syllables[1].key == 58);
        expectEquals(phrase.length(), 20 * ticksPerStep);

        const auto fails = [&](const char* command, const var& args, const char* why) {
            const auto before = s.project();
            const auto result = s.run(command, args);
            expect(! result.ok() && result.error().contains(why), String(command) + ": " + result.error());
            expect(s.project() == before);
        };
        const auto write = [&](const char* text, const char* notes) { return makeArgs({ { "vocal", s.vocal }, { "phrases", list({ makeArgs({ { "bar", 9 }, { "text", text }, { "notes", notes } }) }) } }); };
        fails("vocal.write", write("one two three", "A4 A4"), "3 syllables, but there are 2 notes");
        fails("vocal.write", write("", "A4"), "0 syllables");
        fails("vocal.write", write("one", "H4"), "not a note");
        fails("vocal.addTrack", makeArgs({ { "voice", "nobody" } }), "There is no voice");
        fails("vocal.addTrack", makeArgs({ { "engine", "kokoro" }, { "delivery", "sung" } }), "can do: rap, spoken");
        fails("vocal.setPhrase", makeArgs({ { "phrase", s.first }, { "text", "too short" } }), "Divide words");
        fails("vocal.setPhrase", makeArgs({ { "phrase", s.first }, { "pronounce", "legacy = L EH G" } }), "write a pronunciation");
        fails("vocal.setPhrase", makeArgs({ { "phrase", s.first }, { "pronounce", "camel = K AE1 M AH0 L" } }), "not in this phrase");
        fails("vocal.setSyllables", makeArgs({ { "phrase", s.first }, { "syllables", list({ makeArgs({ { "index", 1 }, { "start", 0 } }) }) } }), "order of the words");
        fails("vocal.setSyllables", makeArgs({ { "phrase", s.first }, { "syllables", list({ makeArgs({ { "index", 0 }, { "start", -240 } }) }) } }), "before the start");
        fails("vocal.removePhrases", makeArgs({ { "ids", list({ s.first, 99999 }) } }), "no phrase");

        const auto strange = s.run("vocal.write", write("xqzv time", "A4 A4"));
        expect(strange.ok() && strange.output["unknownWords"][0] == var("xqzv"), "unknown words are reported");
        expect(s.run("vocal.setPhrase", makeArgs({ { "phrase", strange.output["ids"][0] }, { "pronounce", "xqzv = Z EH1 V" } })).ok());
        expect(Vocals::unknownWords(*s.project().findPhrase(strange.output["ids"][0])).isEmpty());
        expect(s.run("vocal.setPhrase", makeArgs({ { "phrase", strange.output["ids"][0] }, { "text", "xqzv line" } })).ok());
        expect(Vocals::unknownWords(*s.project().findPhrase(strange.output["ids"][0])).isEmpty(), "a pronunciation stays with its word");

        expect(s.run("vocal.write", write("legacy", "A4 A4 A4")).ok(), "words without hyphens are divided if the notes ask for it");
        expect((int) s.track().phrases->size() == 3, "a phrase replaces the one at its place");
        s.store.undo();
        expectEquals(s.track().phrases->back().text(), String("xqzv line"));

        expect(s.run("vocal.setSyllables", makeArgs({ { "phrase", s.second }, { "syllables", list({ makeArgs({ { "index", 0 }, { "start", 240 }, { "key", 60 } }) }) } })).ok());
        const auto& moved = *s.project().findPhrase(s.second);
        expect(moved.start == 2 * 3840 + 240 && moved.syllables[0].start == 0 && moved.syllables[1].start == 720 && moved.syllables[0].key == 60, "a phrase starts with its first syllable");
    }

    void testNotesAndLyrics() {
        beginTest("Words may get more or fewer syllables than notes");
        {
            Song s;
            const auto phrase = [&]() -> const VocalPhrase& { return *s.project().findPhrase(s.first); };
            const int end = phrase().end();
            const auto write = [&](const char* text, bool fit) { return s.run("vocal.setPhrase", makeArgs({ { "phrase", s.first }, { "text", text }, { "fit", fit } })).ok(); };
            expect(! write("Pha-raoh's le-ga-cy to-day", false), "not unless it was asked for");
            expect(write("Pha-raoh's le-ga-cy to-day", true));
            expectEquals((int) phrase().syllables.size(), 7);
            expectEquals(phrase().end(), end);
            expect(write("gold", true));
            expectEquals((int) phrase().syllables.size(), 1);
            expectEquals(phrase().syllables[0].length, end - phrase().start);
            expect(! write("", true));
        }

        beginTest("Reports list phrases and what is missing");
        {
            Song s;
            const auto phrases = ProjectReport::summary(s.project())["vocals"][0]["phrases"];
            expectEquals(phrases.size(), 2);
            expect(phrases[0].toString().startsWith(String(s.first) + ":") && phrases[0].toString().endsWith("(no take)"), phrases[0].toString());
            s.run("vocal.setPhrase", makeArgs({ { "phrase", s.first }, { "text", "Zzq-xy le-ga-cy," } }));
            SampleLibrary library;
            const auto warnings = juce::JSON::toString(ProjectReport::check(s.project(), library, nullptr, {})["warnings"]);
            expect(warnings.contains("2 phrases have no audio yet") && warnings.contains("how to say"), warnings);
        }

        beginTest("Melodies come from channels, and lyrics from text and .lrc files");
        test::Session s;
        s.store.reset(createEmptyProject());
        const auto channel = s.run("channel.add", makeArgs({ { "instrument", "synth" } })).id();
        const auto pattern = s.run("pattern.write", makeArgs({ { "bars", 1 }, { "parts", list({ makeArgs({ { "channel", channel }, { "notes", "A4:4 C5+E5 D5:8" } }) }) } })).id();
        s.addClip("pattern", pattern, s.track(), 3840, 2 * 3840);
        const auto vocal = s.run("vocal.addTrack", makeArgs({})).id();
        const auto from = [&](const char* text) { return s.run("vocal.fromNotes", makeArgs({ { "vocal", vocal }, { "channel", channel }, { "text", text } })); };
        expect(from("one two three\nfour").error().contains("2 notes before the melody"), from("one two three\nfour").error());
        expect(from("one two three\nfour five six seven").error().startsWith("Line 2"));
        const auto made = from("one two three\nle-ga-cy");
        expect(made.ok(), made.error());
        const auto& phrases = *s.project().vocals.front().phrases;
        expect(phrases.size() == 2 && phrases[0].start == 3840 && phrases[1].start == 7680 && phrases[0].syllables[1].key == 64, "repeated patterns count twice, and chords by their highest note");

        const auto lrc = s.run("vocal.importLyrics", makeArgs({ { "vocal", vocal }, { "text", "[ar:Nobody]\n[00:16.00]Born by the Nile\n[00:18.02]when the water ran red\n\n[Chorus]\nlegacy" } }));
        expect(lrc.ok() && lrc.output["ids"].size() == 3, lrc.error());
        const auto* line = s.project().findPhrase(lrc.output["ids"][1]);
        expect(line->start == 36 * 960 && line->syllables.size() == 6, "times are rounded to steps, and words are divided");
        expect(s.project().findPhrase(lrc.output["ids"][2])->start % 3840 == 0);
        expect(! s.run("vocal.importLyrics", makeArgs({ { "vocal", vocal }, { "text", "[ar:Nobody]" } })).ok());
    }

    void testTakes() {
        beginTest("A new take keeps what was done to the clip");
        Song s;
        const auto take = [&](const char* path, int length) { return s.run("vocal.setTake", makeArgs({ { "phrase", s.second }, { "path", path }, { "lead", 240 }, { "length", length } })); };
        expect(Vocals::stateOf(s.project(), s.track(), *s.project().findPhrase(s.second)) == Vocals::State::empty);
        const Id clip = (int) take("C:/a.wav", 6000).output["clip"];
        expect(s.project().findClip(clip)->start == 2 * 3840 - 240 && s.project().findClip(clip)->track == s.track().track);
        expect(Vocals::stateOf(s.project(), s.track(), *s.project().findPhrase(s.second)) == Vocals::State::current);
        s.run("clips.set", makeArgs({ { "clips", list({ makeArgs({ { "id", clip }, { "gain", 0.5 }, { "fadeOut", 300 }, { "start", 2 * 3840 - 200 } }) }) } }));
        s.run("vocal.setPhrase", makeArgs({ { "phrase", s.second }, { "seed", 2 } }));
        expect(Vocals::stateOf(s.project(), s.track(), *s.project().findPhrase(s.second)) == Vocals::State::outdated);
        expect((int) take("C:/b.wav", 6100).output["clip"] == clip);
        const auto& c = *s.project().findClip(clip);
        expect(c.gain == 0.5f && c.fadeOut == 300 && c.start == 2 * 3840 - 200 && c.length == 6100 && s.project().findSample(c.source)->path == "C:/b.wav");
        s.run("clips.set", makeArgs({ { "clips", list({ makeArgs({ { "id", clip }, { "length", 3000 } }) }) } }));
        take("C:/c.wav", 6200);
        expectEquals(s.project().findClip(clip)->length, 3000);
        s.run("vocal.setPhrase", makeArgs({ { "phrase", s.second }, { "start", 4 * 3840 } }));
        expectEquals(s.project().findClip(clip)->start, 4 * 3840 - 200);
        expect(Vocals::stateOf(s.project(), s.track(), *s.project().findPhrase(s.second)) == Vocals::State::current, "moving a phrase does not change its sound");
        s.run("project.set", makeArgs({ { "bpm", 90 } }));
        expect(Vocals::stateOf(s.project(), s.track(), *s.project().findPhrase(s.second)) == Vocals::State::outdated, "another tempo does");
        s.run("vocal.setTake", makeArgs({ { "phrase", s.first }, { "path", "C:/d.wav" }, { "lead", 240 }, { "length", 5000 } }));
        const auto& early = *s.project().findClip(s.project().findPhrase(s.first)->clip);
        expect(early.start == 0 && early.audioOffset > 0.0 && early.length == 4760, "the lead is cut off at the start of the song");
        s.run("vocal.removePhrases", makeArgs({ { "ids", list({ s.second }) } }));
        expect(s.project().findClip(clip) == nullptr);
        s.run("vocal.removeTrack", makeArgs({ { "vocal", s.vocal }, { "keepAudio", true } }));
        expect(s.project().vocals.empty() && s.project().clips->size() == 1);
    }

    void testFiles() {
        beginTest("Vocals are saved, and damaged ones are repaired");
        Song s;
        s.run("vocal.setPhrase", makeArgs({ { "phrase", s.first }, { "pronounce", "legacy = L EY1 G AH0 S IY0" }, { "expression", 0.8 }, { "seed", 77 } }));
        s.run("vocal.setTake", makeArgs({ { "phrase", s.first }, { "path", "C:/a.wav" }, { "length", 5000 } }));
        Project loaded;
        expect(ProjectSerializer::fromJson(ProjectSerializer::toJson(s.project()), loaded).wasOk());
        expect(loaded == s.project());
        for (const auto* word : { "vulkan", "backend", "quality" })
            expect(! ProjectSerializer::toJson(s.project()).containsIgnoreCase(word), "a project does not depend on the computer");
        expect(! ProjectSerializer::toJson(createDefaultProject()).contains("vocals"), "projects without vocals look as before");

        expect(ProjectSerializer::fromJson(R"({"format":"sonarium-project","version":1,"vocals":[{"id":5,"engine":"future","voice":"x","delivery":"?","track":99,"transpose":900,"phrases":[
            {"id":5,"start":-4,"syllables":[{"text":"b","start":500,"length":-3,"key":999},{"text":"a","start":100,"length":9000,"joined":true},{"text":"c","start":500}],"take":{"clip":12345,"made":"x"}},
            {"id":6,"start":999999999,"syllables":[]},{"id":7,"start":4,"syllables":[{"text":"d"}]},7]},"nonsense"]})", loaded).wasOk());
        const auto& v = loaded.vocals.front();
        expect(v.engine == "future" && v.track == 0 && v.transpose == 24 && v.phrases->size() >= 1);
        for (const auto& x : *v.phrases) {
            expect(x.clip == 0 && ! x.syllables.empty() && x.syllables.front().start == 0 && ! x.syllables.front().joined && x.id < loaded.nextId);
            for (size_t i = 1; i < x.syllables.size(); ++i)
                expect(x.syllables[i].start >= x.syllables[i - 1].end());
        }
    }

    void testDelivery() {
        beginTest("Words are placed on the beat");
        Song s;
        Delivery::Plan plan;
        expect(Delivery::plan(s.project(), s.track(), *s.project().findPhrase(s.first), plan).wasOk());
        expect(plan.words.size() == 2 && plan.words[0].notes.size() == 2);
        expectWithinAbsoluteError(plan.words[1].start, Delivery::lead + 1.0, 1.0e-6); // two beats at 120 BPM
        s.run("project.set", makeArgs({ { "swing", 1.0 } }));
        s.run("vocal.write", makeArgs({ { "vocal", s.vocal }, { "phrases", list({ makeArgs({ { "bar", 1 }, { "text", "one two three" }, { "notes", "A4:1 A4 A4" } }) }) } }));
        expect(Delivery::plan(s.project(), s.track(), s.track().phrases->front(), plan).wasOk());
        expectWithinAbsoluteError(plan.words[1].start, Delivery::lead + 0.125 + 0.0625, 1.0e-6); // swing delays every second step by half a step

        Delivery::Speech speech;
        speech.audio.resize(48000);
        for (size_t i = 0; i < speech.audio.size(); ++i) // a tone that starts with each word
            speech.audio[i] = (i / 12000) % 2 == 1 ? 0.4f * std::sin((float) i * 0.0393f) : 0.0f; // 150 Hz
        speech.words = { { 0.5, 1.0 }, { 1.5, 2.0 } };
        plan.words.resize(2);
        plan.words[0].start = 0.12, plan.words[0].end = 0.42;
        plan.words[1].start = 0.92, plan.words[1].end = 1.72;
        plan.length = 2.0;
        const auto fitted = Delivery::fit(speech, plan);
        expectEquals((int) fitted.size(), 48000);
        const auto level = [&](double from, double to) {
            float peak = 0.0f;
            for (auto i = (size_t) (from * 24000); i < (size_t) (to * 24000); ++i)
                peak = std::max(peak, std::abs(fitted[i]));
            return peak;
        };
        expect(level(0.2, 0.35) > 0.3f && level(0.5, 0.85) < 0.05f && level(1.0, 1.6) > 0.3f, "sound where the words are, and silence between them");
        const auto pitch = Delivery::pitchOf(fitted, 24000.0);
        expectWithinAbsoluteError(pitch[60], 150.0f, 3.0f, "stretched without another pitch");

        beginTest("Fast lines follow speech between the beats, and are performed slower");
        Song fast;
        fast.run("vocal.write", makeArgs({ { "vocal", fast.vocal }, { "phrases", list({ makeArgs({ { "bar", 1 }, { "text", "king of the sun and" }, { "notes", "A4:1 A4 A4 r A4 A4" } }) }) } }));
        const auto& line = fast.track().phrases->front();
        expect(Delivery::plan(fast.project(), fast.track(), line, plan).wasOk());
        expect(plan.words[0].onBeat && ! plan.words[1].onBeat && plan.words[3].onBeat);
        const auto strict = plan;
        Delivery::Speech natural;
        natural.words = { { 0.0, 0.4 }, { 0.4, 0.5 }, { 0.5, 0.6 }, { 0.8, 1.1 }, { 1.1, 1.2 } };
        Delivery::loosen(plan, natural);
        expect(plan.words[0].start == strict.words[0].start && plan.words[3].start == strict.words[3].start && plan.words[2].end == strict.words[2].end && plan.words[4].end == strict.words[4].end, "the beat holds");
        expectWithinAbsoluteError(plan.words[1].start, strict.words[1].start + Delivery::maxShift, 1.0e-6);
        expect(plan.words[0].end == plan.words[1].start && plan.words[0].notes.back().end == plan.words[1].start, "without gaps");
        for (const auto& w : plan.words)
            expect(w.end - w.start > 0.049);
        const auto slow = Delivery::performance(plan); // eight syllables per second at 120 BPM
        expectWithinAbsoluteError((slow.words[3].start - Delivery::lead) / (plan.words[3].start - Delivery::lead), 8.0 / Delivery::comfortable, 1.0e-6);
        expect(slow.length > plan.length && slow.words[0].start == plan.words[0].start);
        Delivery::Plan relaxed;
        expect(Delivery::plan(s.project(), s.track(), *Song().project().findPhrase(s.first), relaxed).wasOk());
        expect(Delivery::performance(relaxed).length == relaxed.length, "slow lines stay as they are");

        beginTest("Late singing is noticed and moved");
        Delivery::Plan sung;
        expect(Delivery::plan(s.project(), s.track(), *Song().project().findPhrase(s.first), sung).wasOk());
        for (const double late : { 0.0, 0.06, 0.15 }) {
            std::vector<float> voice((size_t) (sung.length * 24000.0), 0.0f);
            for (const auto& w : sung.words)
                for (const auto& n : w.notes) // a tone that fades on each note
                    for (auto i = (size_t) ((n.start + late) * 24000.0); i < std::min(voice.size(), (size_t) ((n.end + late) * 24000.0)); ++i)
                        voice[i] = 0.3f * std::exp((float) -((double) i / 24000.0 - n.start - late) * 8.0f) * (std::sin((float) i * 0.05f) + std::sin((float) i * 0.21f));
            expectWithinAbsoluteError(Delivery::lateness(voice, 24000.0, sung), late, 0.011);
            const auto length = voice.size();
            Delivery::advance(voice, 24000.0, late);
            expect(voice.size() == length);
            expectWithinAbsoluteError(Delivery::lateness(voice, 24000.0, sung), 0.0, 0.011);
        }
        expect(Delivery::lateness(std::vector<float>(48000, 0.0f), 24000.0, sung) == 0.0, "silence has no rhythm");

        beginTest("Takes are finished");
        const auto finished = Delivery::finish(fitted, 24000.0);
        expect(std::abs(finished.getNumSamples() - 96000) < 3 && finished.getMagnitude(0, finished.getNumSamples()) < 0.9f && finished.getSample(0, 0) == 0.0f);
    }

    void testRenderer() {
        beginTest("Phrases are rendered, cached and resumed");
        installMadeUpFiles();
        const VocalSettings settings { "cpu", VocalSettings::Quality::draft };
        Song s("kokoro");
        MadeUpEngine engine;
        const auto runner = [&](const auto& job, const auto& finished, const auto& cancelled) { return engine(job, finished, cancelled); };
        {
            engine.stopAfter = 1;
            engine.ending = Generation::Outcome::failed;
            VocalRenderer r(s.project(), { s.first, s.second }, settings, runner, notebook);
            const auto status = finish(r);
            expect(status.finished && status.result.failed() && status.text.contains("Made-up trouble"));
        }
        {
            engine.stopAfter = 1000;
            engine.ending = Generation::Outcome::done;
            engine.requests = 0;
            VocalRenderer r(s.project(), { s.first, s.second }, settings, runner, notebook);
            const auto status = finish(r);
            expect(status.result.wasOk() && status.done == 2 && status.progress == 1.0, status.text);
            expectEquals(engine.requests, 1); // the other one was done before the trouble
            const auto takes = r.collect();
            expect(takes.size() == 2 && takes[0].file.existsAsFile() && r.collect().empty());
        }
        const int before = engine.jobs;
        {
            VocalRenderer r(s.project(), { s.first, s.second }, { "vulkan", VocalSettings::Quality::high }, runner, notebook);
            const auto status = finish(r);
            expect(status.result.wasOk() && engine.jobs == before && r.collect()[0].fromCache, "a result does not depend on what calculated it");
        }

        beginTest("The singing engine keeps finished phrases when it stops");
        Song sung("soulx");
        {
            engine = {};
            engine.stopAfter = 2; // the voice and one of two phrases; the spoken lines are in the cache already
            engine.ending = Generation::Outcome::outOfMemory;
            VocalRenderer r(sung.project(), { sung.first, sung.second }, settings, runner, notebook);
            const auto status = finish(r);
            expect(status.result.failed() && status.done == 1 && r.collect().size() == 1, status.text);
            engine = {};
            VocalRenderer again(sung.project(), { sung.first, sung.second }, settings, runner, notebook);
            const auto rest = finish(again);
            expect(rest.result.wasOk() && rest.done == 2, rest.text);
            expectEquals(engine.requests, 1);

            sung.run("vocal.setTrack", makeArgs({ { "vocal", sung.vocal }, { "delivery", "sung" } }));
            VocalRenderer melody(sung.project(), { sung.first }, settings, runner, notebook);
            expect(finish(melody).result.wasOk());
            const auto line = juce::JSON::parse(engine.score)[0];
            expect(line["phoneme"].toString().contains("en_F-EH1 en_R-OW0-Z"), "each syllable is sung with its own sounds: " + line["phoneme"].toString());
        }

        beginTest("A graphics card that calculates wrongly is not used");
        {
            Song checked("kokoro");
            checked.run("vocal.setPhrase", makeArgs({ { "phrase", checked.first }, { "seed", 9 } }));
            engine = {};
            const auto faulty = [&](const GenerationJob& job, const auto& finished, const auto& cancelled) {
                const auto result = engine(job, finished, cancelled);
                if (job.backend != "cpu")
                    for (const auto& r : job.requests) { // a constant instead of a voice
                        r.target.deleteFile();
                        std::unique_ptr<juce::OutputStream> stream(r.target.createOutputStream());
                        juce::AudioBuffer<float> flat(1, 96000);
                        for (int i = 0; i < 96000; ++i)
                            flat.setSample(0, i, 0.2f);
                        juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions {}.withSampleRate(24000).withNumChannels(1).withBitsPerSample(16))->writeFromAudioSampleBuffer(flat, 0, 96000);
                    }
                return result;
            };
            VocalRenderer r(checked.project(), { checked.first }, {}, faulty, notebook);
            const auto status = finish(r);
            expect(status.result.wasOk(), status.text);
            expectEquals(engine.backends.joinIntoString(" "), String("cpu vulkan cpu"));
            Catalogue::folder().getChildFile("graphics-test.json").deleteFile();
            checked.run("vocal.setPhrase", makeArgs({ { "phrase", checked.first }, { "seed", 10 } }));
            engine = {};
            for (int round = 0; round < 2; ++round) { // a good one is tested only once
                VocalRenderer good(checked.project(), { round == 0 ? checked.first : checked.second }, {}, runner, notebook);
                expect(finish(good).result.wasOk());
            }
            expect(engine.backends.joinIntoString(" ").startsWith("cpu vulkan vulkan") && engine.backends.size() <= 4, engine.backends.joinIntoString(" "));
        }

        beginTest("Faults end with an explanation");
        s.run("vocal.setPhrase", makeArgs({ { "phrase", s.first }, { "text", "xqzv is le-ga-cy" } }));
        VocalRenderer strange(s.project(), { s.first }, settings, runner, notebook);
        expect(finish(strange).text.contains("Nobody knows how to say: xqzv"), strange.status().text);
        VocalRenderer nothing(s.project(), { 99999 }, settings, runner, notebook);
        expect(finish(nothing).result.failed());
        {
            Song slow("kokoro");
            slow.run("vocal.setPhrase", makeArgs({ { "phrase", slow.first }, { "seed", 5 } }));
            VocalRenderer r(slow.project(), { slow.first }, settings, [](const auto&, const auto&, const auto& cancelled) {
                while (! cancelled())
                    juce::Thread::sleep(1);
                return Generation::Result { Generation::Outcome::cancelled, "Cancelled" };
            }, notebook);
            juce::Thread::sleep(30);
            r.cancel();
            expectEquals(finish(r).text, String("Cancelled"));
        }
        {
            // The real second process, with a library that is none
            Song broken("kokoro");
            broken.run("vocal.setPhrase", makeArgs({ { "phrase", broken.first }, { "seed", 6 } }));
            VocalRenderer r(broken.project(), { broken.first }, settings, Generation::run, notebook);
            const auto status = finish(r);
            expect(status.finished && status.result.failed() && status.text.contains("audiocpp.dll"), status.text);
        }

        beginTest("The cache stays within its limit");
        VocalRenderer::trimCache(0);
        expectEquals(VocalRenderer::cacheFolder().getNumberOfChildFiles(juce::File::findFiles, "*"), 0);
        expect(VocalRenderer::cacheFolder().findChildFiles(juce::File::findFiles, true).isEmpty());
    }

    void testSetup() {
        beginTest("The backend and quality follow the hardware");
        Hardware small = notebook;
        small.freeMemory = small.videoMemory = (juce::int64) 2e9;
        VocalSetup setup;
        expect(VocalSetup::choose({}, notebook, "soulx", setup).wasOk() && setup.backend == "vulkan" && setup.quality == VocalSettings::Quality::balanced);
        expect(VocalSetup::choose({ "cpu", VocalSettings::Quality::automatic }, notebook, "soulx", setup).wasOk() && setup.backend == "cpu" && setup.steps == 8);
        const auto refused = VocalSetup::choose({}, small, "soulx", setup).getErrorMessage();
        expect(refused.contains("needs 3.2 GB") && refused.contains("Kokoro"), refused);
        expect(VocalSetup::choose({}, small, "kokoro", setup).wasOk());
        expect(VocalSetup::choose({ "cuda", VocalSettings::Quality::automatic }, notebook, "soulx", setup).getErrorMessage().contains("no NVIDIA"));
        Hardware desktop { "CPU", 8, (juce::int64) 32e9, (juce::int64) 20e9, "GeForce", true, false, (juce::int64) 7e9 };
        expect(VocalSetup::choose({ "cuda", VocalSettings::Quality::automatic }, desktop, "soulx", setup).getErrorMessage().contains("not installed"));
        expect(VocalSetup::choose({}, desktop, "soulx", setup).wasOk() && setup.backend == "vulkan" && setup.steps == 32);
        Hardware none = notebook;
        none.graphics.clear();
        expect(VocalSetup::choose({}, none, "soulx", setup).wasOk() && setup.backend == "cpu");

        juce::String message;
        test::TemporaryFolder dir;
        dir.file("x.gguf").replaceWithText("something else");
        expect(Catalogue::import(dir.file("x.gguf"), message).getErrorMessage().contains("not one of the files"));
        removeMadeUpFiles();
        expect(VocalSetup::choose({}, notebook, "kokoro", setup).getErrorMessage().contains("install_vocals.ps1"));
    }

    void testSession() {
        beginTest("Installed engines make sound");
        if (test::InstalledEngines::folder.isEmpty()) {
            logMessage("Skipped: set SONARIUM_VOCALS to the folder of the installed engines");
        } else {
            const test::InstalledEngines engines;
            Song s("kokoro");
            s.run("vocal.setPhrase", makeArgs({ { "phrase", s.first }, { "seed", juce::Random::getSystemRandom().nextInt(1000000) } })); // not from the cache
            VocalRenderer r(s.project(), { s.first }, { "cpu", VocalSettings::Quality::draft });
            const auto status = finish(r);
            expect(status.result.wasOk(), status.result.getErrorMessage());
            const auto takes = r.collect();
            expect(takes.size() == 1 && ! takes.front().fromCache && takes.front().file.getSize() > 100000);
        }

        beginTest("The session places takes in one undo step");
        installMadeUpFiles();
        Song s("kokoro");
        test::TemporaryFolder dir;
        MadeUpEngine engine;
        const auto before = s.project();
        VocalJob job(s.project(), phrasesToRender(s.project()), { "cpu", VocalSettings::Quality::draft }, dir.folder, [&](const auto& a, const auto& b, const auto& c) { return engine(a, b, c); }, notebook);
        expect(job.isWaiting(s.first));
        for (bool finished = false; ! finished; juce::Thread::sleep(5)) {
            finished = job.status().finished;
            expect(job.update(s.project(), [&](const auto& name, const auto& args, const auto& key) { return s.run(name, args, key); }).wasOk());
        }
        expect(! job.isWaiting(s.first) && phrasesToRender(s.project()).empty(), job.status().text);
        expect(s.project().clips->size() == 2 && ProjectFile::missingSamples(s.project()).empty());
        s.store.undo();
        expect(s.project().clips->empty() && s.project().samples.empty() && s.project().vocals == before.vocals);
        removeMadeUpFiles();
    }

    void runTest() override {
        testWords();
        testCommands();
        testNotesAndLyrics();
        testTakes();
        testFiles();
        testDelivery();
        testRenderer();
        testSetup();
        testSession();
    }
};
static VocalTests vocalTests;
