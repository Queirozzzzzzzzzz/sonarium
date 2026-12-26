#include "vocals/VocalRenderer.h"

#include "project/FactoryContent.h"
#include "vocals/Phonemes.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <numeric>
#include <set>

namespace sonarium {

using juce::String;
using juce::StringArray;
using Quality = VocalSettings::Quality;

// ---- Settings -------------------------------------------------------------------------------

const StringArray& VocalSettings::qualityNames() {
    static const StringArray names { "auto", "draft", "balanced", "high" };
    return names;
}
const StringArray& VocalSettings::backendNames() {
    static const StringArray names { "auto", "cpu", "vulkan", "cuda" };
    return names;
}
String VocalSettings::describe(const String& backend) {
    return backend == "cpu" ? "Processor" : backend == "vulkan" ? "Graphics (Vulkan)" : backend == "cuda" ? "NVIDIA graphics (CUDA)" : "Automatic";
}

static String gigabytes(juce::int64 bytes) { return String((double) bytes / 1.0e9, 1) + " GB"; }
static const char* const installHint = "Run install_vocals.ps1, or import the files in Settings, Vocals";

bool VocalSetup::isInstalled(const String& engine) {
    const auto& packs = Catalogue::packs();
    const auto any = [&](auto test) { return std::any_of(packs.begin(), packs.end(), [&](const auto& p) { return test(p) && Catalogue::isInstalled(p); }); };
    return any([](const auto& p) { return p.isRuntime(); }) && any([](const auto& p) { return p.engine == "kokoro"; }) && any([&](const auto& p) { return p.engine == engine; });
}

juce::Result VocalSetup::choose(const VocalSettings& settings, const Hardware& hardware, const String& engine, VocalSetup& setup) {
    const auto usable = [&](const String& backend) { return Catalogue::runtime(backend).isDirectory() && (backend != "cuda" || hardware.nvidia) && (backend == "cpu" || hardware.graphics.isNotEmpty()); };
    if (settings.backend != "auto" && ! usable(settings.backend))
        return juce::Result::fail(settings.backend == "cuda" && ! hardware.nvidia ? String("This computer has no NVIDIA graphics card")
                                                                                 : "The engine for " + VocalSettings::describe(settings.backend) + " is not installed. " + installHint);
    StringArray backends;
    if (settings.backend != "auto")
        backends.add(settings.backend);
    else
        for (const auto* b : { "cuda", "vulkan", "cpu" })
            if (usable(b))
                backends.add(b);
    if (backends.isEmpty())
        return juce::Result::fail(String("The vocal engines are not installed. ") + installHint);

    const Catalogue::Pack* small = nullptr;
    const Catalogue::Pack* full = nullptr;
    for (const auto& p : Catalogue::packs()) {
        if (p.isRuntime() || ! Catalogue::isInstalled(p))
            continue;
        if (p.engine == "kokoro")
            setup.speaker = &p;
        if (p.engine == "soulx")
            (p.precision == "f16" ? full : small) = &p;
    }
    if (setup.speaker == nullptr)
        return juce::Result::fail(String("The Kokoro model is not installed. ") + installHint);
    if (engine == "soulx" && small == nullptr && full == nullptr)
        return juce::Result::fail(String("The SoulX-Singer model is not installed. ") + installHint);

    // Kokoro calculates wrongly on some NVIDIA cards and is fast on the processor
    const auto speechBackend = [&](const String& backend) { return backend == "cuda" ? String("cpu") : backend; };
    String shortage;
    for (const auto& backend : backends) {
        auto quality = settings.quality;
        if (quality == Quality::automatic)
            quality = backend == "cuda" ? Quality::high : backend == "vulkan" && ! hardware.sharedMemory ? Quality::high : backend == "vulkan" ? Quality::balanced : Quality::draft;
        for (;;) {
            const auto* singer = quality == Quality::high && full != nullptr ? full : small != nullptr ? small : full;
            const auto* biggest = engine == "soulx" ? singer : setup.speaker;
            const bool ownMemory = backend != "cpu" && ! hardware.sharedMemory;
            const auto needed = ownMemory ? biggest->videoMemory : biggest->memory;
            const auto there = ownMemory ? hardware.videoMemory : hardware.freeMemory;
            if (needed <= there) {
                setup.backend = backend;
                setup.runtime = Catalogue::runtime(backend);
                setup.speechBackend = speechBackend(backend);
                setup.speechRuntime = Catalogue::runtime(setup.speechBackend);
                if (! setup.speechRuntime.isDirectory())
                    return juce::Result::fail("With CUDA, the processor engine is needed as well. " + String(installHint));
                setup.singer = engine == "soulx" ? singer : nullptr;
                setup.quality = quality;
                setup.steps = quality == Quality::draft ? 8 : quality == Quality::balanced ? 16 : 32;
                return juce::Result::ok();
            }
            if (shortage.isEmpty())
                shortage = biggest->name + " needs " + gigabytes(needed) + " of free " + (ownMemory ? "graphics memory" : "memory") + ", and there is " + gigabytes(there) + ".";
            if (settings.quality != Quality::automatic || singer != full || small == nullptr)
                break;
            quality = Quality::balanced; // the smaller file
        }
    }
    // Refused before loading; say what does fit
    if (engine == "soulx" && settings.quality == Quality::high && full != nullptr && small != nullptr && small->memory <= hardware.freeMemory)
        return juce::Result::fail(shortage + " The balanced quality fits");
    if (engine == "soulx" && setup.speaker->memory <= hardware.freeMemory)
        return juce::Result::fail(shortage + " Close other programs, or use the Kokoro engine, which fits");
    return juce::Result::fail(shortage + " Close other programs and try again");
}

// ---- Files ----------------------------------------------------------------------------------

juce::File VocalRenderer::cacheFolder() { return Catalogue::folder().getChildFile("cache"); }

void VocalRenderer::trimCache(juce::int64 maxBytes) {
    auto files = cacheFolder().findChildFiles(juce::File::findFiles, true);
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
    juce::int64 total = 0;
    for (const auto& f : files)
        if ((total += f.getSize()) > maxBytes)
            f.deleteFile();
}

static String keyOf(const String& everything) { return juce::SHA256(everything.toUTF8()).toHexString().substring(0, 32); }

static bool readAudio(const juce::File& file, std::vector<float>& audio, double& rate) {
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > 100000000)
        return false;
    juce::AudioBuffer<float> buffer(1, (int) reader->lengthInSamples);
    reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, false);
    audio.assign(buffer.getReadPointer(0), buffer.getReadPointer(0) + buffer.getNumSamples());
    rate = reader->sampleRate;
    return true;
}

/** Speech on the beat. A word starts with its consonants, but the beat is heard where the vowel begins, so all of it comes a
    little sooner. The time was measured for each engine: rises of the sound against the notes. */
static juce::AudioBuffer<float> fitted(const Delivery::Speech& speech, const Delivery::Plan& plan, double sooner) {
    auto audio = Delivery::fit(speech, plan);
    Delivery::advance(audio, speech.rate, sooner);
    return Delivery::finish(audio, speech.rate);
}

static juce::Result writeTake(const juce::File& target, const juce::AudioBuffer<float>& audio) {
    if (audio.getMagnitude(0, audio.getNumSamples()) < 1.0e-3f)
        return juce::Result::fail("The engine made silence");
    target.getParentDirectory().createDirectory();
    const juce::TemporaryFile temporary(target);
    {
        std::unique_ptr<juce::OutputStream> stream(temporary.getFile().createOutputStream());
        const auto writer = stream == nullptr ? nullptr : juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions {}.withSampleRate(Delivery::finishedRate).withNumChannels(1).withBitsPerSample(24));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()))
            return juce::Result::fail("Could not write " + target.getFullPathName() + ". The disk may be full");
    }
    return temporary.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail("Could not write " + target.getFullPathName());
}

// ---- What the models are asked --------------------------------------------------------------

/** Kokoro speaks words that are given as sounds, and tells when each one is heard. */
static GenerationRequest speechRequest(const String& voice, const std::vector<Delivery::Slot>& words, double speed, int seed) {
    GenerationRequest r;
    StringArray text, sounds;
    for (const auto& w : words) {
        text.add(w.text);
        const auto last = w.text.getLastCharacter();
        sounds.add(Phonemes::toIpa(w.phonemes, Phonemes::isWeak(w.text)) + (String(",.!?:").containsChar(last) ? String::charToString(last) : String()));
    }
    r.text = text.joinIntoString(" ");
    r.language = voice.startsWithChar('b') ? "en-gb" : "en-us";
    r.options = { { "voice_id", voice }, { "seed", String(seed) }, { "speed", String(speed, 2) }, { "return_timestamps", "true" } };
    r.lists["phonemes"].add(sounds.joinIntoString(" "));
    r.target = VocalRenderer::cacheFolder().getChildFile("speech").getChildFile(keyOf("speech1|" + Catalogue::version() + "|" + voice + "|" + String(speed, 2) + "|" + String(seed) + "|" + sounds[0] + "|" + r.lists["phonemes"][0]) + ".wav");
    return r;
}

static bool readSpeech(const juce::File& file, size_t words, Delivery::Speech& speech) {
    const auto info = Generation::readInfo(file);
    if (! info || info->words.size() != words || ! readAudio(file, speech.audio, speech.rate))
        return false;
    for (const auto& w : info->words)
        speech.words.push_back({ w.start, std::max(w.start, w.end) });
    return true;
}

/** The line whose voice SoulX-Singer takes on. */
static std::vector<Delivery::Slot> referenceWords() {
    std::vector<Delivery::Slot> result;
    for (const auto& word : StringArray::fromTokens("Listen, I walk in the fire and I never look down.", " ", {}))
        result.push_back({ word, Phonemes::lookUp(word), {}, 0.0, 0.0 });
    return result;
}

/** A score in the form of SoulX-Singer: sounds, seconds, keys and kinds of notes in rows of the same length. */
struct Score {
    StringArray sounds, seconds, keys, kinds, pitch;
    double at = 0.0;

    void add(const String& sound, double until, int key, int kind) {
        const double length = until - at;
        if (length <= 1.0e-6)
            return;
        sounds.add(sound);
        seconds.add(String(length, 4));
        keys.add(String(key));
        kinds.add(String(kind));
        at = until;
    }
    void rest(double until) { add("<SP>", until, 0, 1); }
    void setPitch(const std::vector<float>& curve) {
        for (const float hz : curve)
            pitch.add(String(hz, 1));
    }
    juce::Result write(const juce::File& file, const String& text) const {
        auto* o = new juce::DynamicObject();
        const juce::var segment(o);
        o->setProperty("index", "line");
        o->setProperty("language", "English");
        o->setProperty("time", juce::Array<juce::var> { 0, (int) (at * 1000.0) });
        o->setProperty("text", text);
        o->setProperty("phoneme", sounds.joinIntoString(" "));
        o->setProperty("duration", seconds.joinIntoString(" "));
        o->setProperty("note_pitch", keys.joinIntoString(" "));
        o->setProperty("note_type", kinds.joinIntoString(" "));
        if (! pitch.isEmpty())
            o->setProperty("f0", pitch.joinIntoString(" "));
        file.getParentDirectory().createDirectory();
        return file.replaceWithText(juce::JSON::toString(juce::Array<juce::var> { segment }, true)) ? juce::Result::ok() : juce::Result::fail("Could not write " + file.getFullPathName());
    }
};
static String soundOf(const StringArray& phonemes) { return "en_" + phonemes.joinIntoString("-"); }

/** Describes the spoken reference line, once per voice. */
static juce::Result writeReferenceScore(const juce::File& speechFile, const juce::File& target) {
    const auto words = referenceWords();
    Delivery::Speech speech;
    if (! readSpeech(speechFile, words.size(), speech))
        return juce::Result::fail("The reference line of this voice is unusable");
    const auto curve = Delivery::pitchOf(speech.audio, speech.rate);
    Score score;
    StringArray text;
    for (size_t i = 0; i < words.size(); ++i) {
        const auto place = speech.words[i];
        if (place.getStart() - score.at > 0.05)
            score.rest(place.getStart());
        std::vector<float> voiced;
        for (auto k = (size_t) (place.getStart() / Delivery::frame); k < std::min(curve.size(), (size_t) (place.getEnd() / Delivery::frame)); ++k)
            if (curve[k] > 0.0f)
                voiced.push_back(curve[k]);
        std::sort(voiced.begin(), voiced.end());
        const float hz = voiced.empty() ? 120.0f : voiced[voiced.size() / 2];
        score.add(soundOf(words[i].phonemes), place.getEnd(), juce::roundToInt(69.0 + 12.0 * std::log2(hz / 440.0)), 2);
        text.add(words[i].text);
    }
    score.rest((double) speech.audio.size() / speech.rate);
    score.setPitch(curve);
    return score.write(target, text.joinIntoString(" "));
}

/** Rap: one note per word, whose inner rhythm follows speech. Singing: one note per syllable, at its key and with its own sounds;
    a syllable on several notes is held. */
static Score scoreFor(const Delivery::Plan& plan, VocalDelivery delivery) {
    Score score;
    for (const auto& w : plan.words) {
        if (w.start - score.at > 0.03)
            score.rest(w.start);
        if (delivery == VocalDelivery::sung) {
            auto parts = Phonemes::syllables(w.phonemes);
            while (parts.size() > w.notes.size()) { // more syllables than notes: the last note takes the rest
                parts[parts.size() - 2].addArray(parts.back());
                parts.pop_back();
            }
            for (size_t i = 0; i < w.notes.size(); ++i) {
                if (i > 0 && w.notes[i].start - score.at > 0.03)
                    score.rest(w.notes[i].start);
                score.add(soundOf(parts[std::min(i, parts.size() - 1)]), w.notes[i].end, juce::roundToInt(w.notes[i].key), i < parts.size() ? 2 : 3);
            }
        } else {
            std::vector<double> keys;
            for (const auto& n : w.notes)
                keys.push_back(n.key);
            std::sort(keys.begin(), keys.end());
            score.add(soundOf(w.phonemes), w.end, juce::roundToInt(keys[keys.size() / 2]), 2);
        }
    }
    score.rest(plan.length);
    return score;
}

// ---- The job --------------------------------------------------------------------------------

struct VocalRenderer::Part {
    const VocalTrack* track = nullptr;
    const VocalPhrase* phrase = nullptr;
    String made;
    Delivery::Plan plan, performed; // dense lines are performed slower than they are heard
    GenerationRequest speech, singing;
    juce::File take;
};

VocalRenderer::VocalRenderer(const Project& p, const std::vector<Id>& phrases, const VocalSettings& s, Runner r, const Hardware& h)
    : project(p), wanted(phrases), settings(s), hardware(h), runner(std::move(r)) {
    state.text = "Preparing";
    thread = std::thread([this] { run(); });
}

VocalRenderer::~VocalRenderer() {
    cancelled = true;
    thread.join();
}

VocalRenderer::Status VocalRenderer::status() const {
    const std::scoped_lock guard(lock);
    auto s = state;
    if (! s.finished && s.total > 0) { // moves on within a phrase by how long the ones before took
        const double part = stepSeconds > 0.0 ? 1.0 - std::exp(-1.5 * (double) (juce::Time::currentTimeMillis() - stepStarted) / 1000.0 / stepSeconds) : 0.0;
        s.progress = std::min(1.0, (s.done + 0.9 * part) / s.total);
    }
    return s;
}

std::vector<VocalRenderer::Take> VocalRenderer::collect() {
    const std::scoped_lock guard(lock);
    return std::exchange(takes, {});
}

void VocalRenderer::say(const String& text) {
    const std::scoped_lock guard(lock);
    state.text = text;
}

void VocalRenderer::deliver(Part& part, bool fromCache) {
    part.take.setLastModificationTime(juce::Time::getCurrentTime()); // the cache drops what was not used for longest
    const std::scoped_lock guard(lock);
    takes.push_back({ part.phrase->id, part.take, part.plan.length, part.made, fromCache });
    ++state.done;
    stepStarted = juce::Time::currentTimeMillis();
    if (! fromCache)
        state.audioSeconds += part.plan.length;
}

void VocalRenderer::run() {
    auto result = juce::Result::ok();
    const auto started = juce::Time::getMillisecondCounterHiRes();
    try {
        result = work();
    } catch (const std::exception& e) {
        result = juce::Result::fail(e.what());
    }
    if (cancelled && result.failed())
        result = juce::Result::fail("Cancelled");
    trimCache(cacheLimit);
    const std::scoped_lock guard(lock);
    state.workSeconds = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;
    state.result = result;
    state.text = result.wasOk() ? "Finished" : result.getErrorMessage();
    state.progress = result.wasOk() ? 1.0 : state.progress;
    state.finished = true;
}

juce::Result VocalRenderer::generate(const GenerationJob& job, const std::function<void(int)>& finished) {
    if (job.requests.empty())
        return juce::Result::ok();
    const auto result = runner(job, finished, [this] { return cancelled.load(); });
    {
        const std::scoped_lock guard(lock);
        state.peakMemory = std::max(state.peakMemory, result.peakMemory);
    }
    return result.outcome == Generation::Outcome::done ? juce::Result::ok() : juce::Result::fail(result.message);
}

juce::Result VocalRenderer::work() {
    std::map<String, std::vector<Part>> engines;
    for (const auto id : wanted)
        for (const auto& v : project.vocals)
            if (const auto* phrase = findById(*v.phrases, id)) {
                Part part;
                part.track = &v;
                part.phrase = phrase;
                part.made = Vocals::fingerprint(project, v, *phrase);
                if (const auto planned = Delivery::plan(project, v, *phrase, part.plan); planned.failed())
                    return juce::Result::fail("'" + phrase->text() + "': " + planned.getErrorMessage());
                engines[v.engine].push_back(std::move(part));
            }
    {
        const std::scoped_lock guard(lock);
        for (const auto& [name, parts] : engines)
            state.total += (int) parts.size();
        if (state.total == 0)
            return juce::Result::fail("There are no phrases to render");
    }
    for (auto& [name, parts] : engines) {
        if (findVocalEngine(name) == nullptr)
            return juce::Result::fail("This version of Sonarium has no vocal engine '" + name + "'");
        if (const auto rendered = renderEngine(name, parts); rendered.failed())
            return rendered;
    }
    return juce::Result::ok();
}

/** How alike two results sound, 1 being the same. Compares spectra, as the exact waves differ between processors. */
static double similarity(const juce::File& a, const juce::File& b) {
    constexpr int order = 10, size = 1 << order, bins = 200;
    std::vector<float> values[2];
    juce::dsp::FFT fft(order);
    juce::dsp::WindowingFunction<float> window((size_t) size, juce::dsp::WindowingFunction<float>::hann);
    for (int f = 0; f < 2; ++f) {
        std::vector<float> audio;
        double rate = 0.0;
        if (! readAudio(f == 0 ? a : b, audio, rate))
            return 0.0;
        for (size_t at = 0; at + size <= audio.size(); at += size / 2) {
            std::vector<float> block((size_t) size * 2, 0.0f);
            std::copy_n(audio.begin() + (std::ptrdiff_t) at, size, block.begin());
            window.multiplyWithWindowingTable(block.data(), (size_t) size);
            fft.performFrequencyOnlyForwardTransform(block.data());
            for (int i = 0; i < bins; ++i)
                values[f].push_back(std::log(1.0e-3f + block[(size_t) i]));
        }
    }
    const size_t n = std::min(values[0].size(), values[1].size());
    if (n == 0)
        return 0.0;
    double mean[2] {}, product = 0.0, power[2] {};
    for (int f = 0; f < 2; ++f)
        mean[f] = std::accumulate(values[f].begin(), values[f].begin() + (std::ptrdiff_t) n, 0.0) / (double) n;
    for (size_t i = 0; i < n; ++i) {
        const double x = values[0][i] - mean[0], y = values[1][i] - mean[1];
        product += x * y;
        power[0] += x * x;
        power[1] += y * y;
    }
    return product / std::sqrt(power[0] * power[1] + 1.0e-9);
}

/** Some graphics drivers calculate wrongly without an error. So before one is chosen automatically, it has to make the same
    sound as the processor, once per driver and engine. */
juce::Result VocalRenderer::testGraphics(VocalSetup& setup, const GenerationRequest& example) {
    if (settings.backend != "auto" || setup.backend == "cpu" || ! Catalogue::runtime("cpu").isDirectory())
        return juce::Result::ok();
    const auto model = setup.singer != nullptr ? setup.singer : setup.speaker;
    const auto mark = Catalogue::folder().getChildFile("graphics-test.json");
    auto known = juce::JSON::parse(mark);
    if (known.getDynamicObject() == nullptr)
        known = juce::var(new juce::DynamicObject());
    const juce::Identifier key("t" + keyOf(hardware.graphics + "|" + setup.backend + "|" + Catalogue::version() + "|" + model->id));
    if (! known.hasProperty(key)) {
        say("Testing the graphics card once");
        const juce::File folder = cacheFolder().getChildFile("test");
        double alike = 0.0;
        juce::File files[2];
        auto tested = juce::Result::ok();
        for (int i = 0; i < 2 && tested.wasOk(); ++i) {
            GenerationJob job { i == 0 ? Catalogue::runtime("cpu") : setup.runtime, i == 0 ? String("cpu") : setup.backend, hardware.threads, Catalogue::model(*model),
                                setup.singer != nullptr ? "soulx_singer" : "kokoro_tts", setup.singer != nullptr ? "gen" : "tts", { example } };
            if (setup.singer != nullptr)
                job.requests[0].options["num_steps"] = "2";
            files[i] = job.requests[0].target = folder.getChildFile(i == 0 ? "cpu.wav" : "graphics.wav");
            files[i].withFileExtension("json").deleteFile();
            tested = generate(job, [](int) {});
            if (cancelled)
                return juce::Result::fail("Cancelled");
            if (tested.failed() && i == 0)
                return tested; // says nothing about the graphics card
        }
        if (tested.wasOk())
            alike = similarity(files[0], files[1]);
        known.getDynamicObject()->setProperty(key, alike);
        mark.getParentDirectory().createDirectory();
        mark.replaceWithText(juce::JSON::toString(known));
        folder.deleteRecursively();
    }
    if ((double) known[key] >= 0.9)
        return juce::Result::ok();
    auto processor = settings;
    processor.backend = "cpu";
    return VocalSetup::choose(processor, hardware, setup.singer != nullptr ? "soulx" : "kokoro", setup);
}

juce::Result VocalRenderer::renderEngine(const String& engine, std::vector<Part>& parts) {
    VocalSetup setup;
    const auto chosen = VocalSetup::choose(settings, hardware, engine, setup);

    // What the cache already has does not need any engine
    const auto quality = engine == "kokoro" ? String() : chosen.wasOk() ? setup.singer->id + " " + String(setup.steps) : String();
    std::vector<Part*> open;
    for (auto& part : parts) {
        part.take = cacheFolder().getChildFile("takes").getChildFile(keyOf("take4|" + Catalogue::version() + "|" + part.made + "|" + String(part.phrase->start % ticksPerBeat) + "|" + String(project.swing, 3) + "|" + quality) + ".wav");
        if (part.take.existsAsFile())
            deliver(part, true);
        else
            open.push_back(&part);
    }
    if (open.empty())
        return juce::Result::ok();
    if (chosen.failed())
        return chosen;

    // First the speech: the take itself with Kokoro, otherwise the melody of the words and the voice
    std::map<String, GenerationRequest> speech; // by file, as phrases repeat
    std::map<String, GenerationRequest> references;
    for (auto* part : open) {
        const auto& v = *part->track;
        if (engine == "kokoro" || v.delivery != VocalDelivery::sung) {
            part->speech = speechRequest(v.voice, part->plan.words, 1.2, part->phrase->seed);
            speech[part->speech.target.getFileName()] = part->speech;
        }
        if (engine == "soulx") {
            references[v.voice] = speechRequest(v.voice, referenceWords(), 1.15, 3);
            speech[references[v.voice].target.getFileName()] = references[v.voice];
        }
    }
    GenerationJob speaking { setup.speechRuntime, setup.speechBackend, hardware.threads, Catalogue::model(*setup.speaker), "kokoro_tts", "tts", {} };
    for (const auto& [name, request] : speech)
        if (! Generation::isFinished(request.target))
            speaking.requests.push_back(request);
    if (! speaking.requests.empty()) {
        if (engine == "kokoro")
            if (const auto tested = testGraphics(setup, speaking.requests.front()); tested.failed())
                return tested;
        speaking.runtime = setup.speechRuntime;
        speaking.backend = setup.speechBackend;
        say(engine == "kokoro" ? "Preparing the rhythm and melody of the lines" : "Preparing the delivery");
        if (const auto made = generate(speaking, [](int) {}); made.failed())
            return made;
    }

    if (engine == "kokoro") {
        for (auto* part : open) {
            if (cancelled)
                return juce::Result::fail("Cancelled");
            Delivery::Speech spoken;
            if (! readSpeech(part->speech.target, part->plan.words.size(), spoken))
                return juce::Result::fail("Kokoro did not say where the words of '" + part->phrase->text() + "' are");
            Delivery::loosen(part->plan, spoken);
            if (const auto written = writeTake(part->take, fitted(spoken, part->plan, 0.02)); written.failed())
                return written;
            deliver(*part, false);
        }
        return juce::Result::ok();
    }

    const juce::TemporaryFile scores;
    const auto folder = scores.getFile();
    const juce::ScopeGuard cleanUp { [&] { folder.deleteRecursively(); } };
    GenerationJob singing { setup.runtime, setup.backend, hardware.threads, Catalogue::model(*setup.singer), "soulx_singer", "gen", {} };
    for (const auto& [voice, request] : references)
        if (const auto written = writeReferenceScore(request.target, folder.getChildFile("voice " + voice + ".json")); written.failed())
            return written;
    for (size_t i = 0; i < open.size(); ++i) {
        auto& part = *open[i];
        const auto& v = *part.track;
        Delivery::Speech spoken;
        if (v.delivery != VocalDelivery::sung) {
            if (! readSpeech(part.speech.target, part.plan.words.size(), spoken))
                return juce::Result::fail("Kokoro did not say where the words of '" + part.phrase->text() + "' are");
            Delivery::loosen(part.plan, spoken);
        }
        part.performed = v.delivery == VocalDelivery::sung ? part.plan : Delivery::performance(part.plan);
        auto score = scoreFor(part.performed, v.delivery);
        if (v.delivery != VocalDelivery::sung)
            score.setPitch(Delivery::rapPitch(spoken, part.performed, part.phrase->expression));
        const auto file = folder.getChildFile("line " + String((int) i) + ".json");
        if (const auto written = score.write(file, part.phrase->text()); written.failed())
            return written;
        part.singing.voice = references[v.voice].target;
        part.singing.target = part.take.getSiblingFile(part.take.getFileNameWithoutExtension() + " raw.wav");
        part.singing.options = { { "reference_metadata_file", folder.getChildFile("voice " + v.voice + ".json").getFullPathName() }, { "target_metadata_file", file.getFullPathName() },
                                 { "control", v.delivery == VocalDelivery::sung ? "score" : "melody" }, { "num_steps", String(setup.steps) }, { "guidance_scale", "3" }, { "seed", String(part.phrase->seed) } };
    }
    if (const auto tested = testGraphics(setup, open.front()->singing); tested.failed())
        return tested;
    singing.runtime = setup.runtime;
    singing.backend = setup.backend;
    for (auto* part : open)
        singing.requests.push_back(part->singing);
    say("Rendering with " + VocalSettings::describe(setup.backend).toLowerCase() + ", " + VocalSettings::qualityNames()[(int) setup.quality] + " quality");
    {
        const std::scoped_lock guard(lock);
        stepStarted = juce::Time::currentTimeMillis();
        stepSeconds = open.front()->performed.length * setup.steps * (setup.backend == "cpu" ? 0.9 : hardware.sharedMemory ? 0.35 : 0.05);
    }
    auto written = juce::Result::ok();
    const auto rendered = generate(singing, [&](int index) {
        auto& part = *open[(size_t) index];
        std::vector<float> audio;
        double rate = 0.0;
        if (! readAudio(part.singing.target, audio, rate)) {
            written = juce::Result::fail("Could not read what the engine made");
            return;
        }
        const bool sung = part.track->delivery == VocalDelivery::sung;
        if (sung)
            Delivery::advance(audio, rate, Delivery::lateness(audio, rate, part.plan));
        Delivery::keepWordsOnly(audio, rate, part.performed);
        if (part.performed.length > part.plan.length) {
            Delivery::Speech slow { std::move(audio), rate, {} };
            for (const auto& w : part.performed.words)
                slow.words.push_back({ w.start, w.end });
            audio = Delivery::fit(slow, part.plan);
        }
        if (! sung)
            Delivery::advance(audio, rate, 0.04); // see fitted
        const auto info = Generation::readInfo(part.singing.target);
        if (const auto stored = writeTake(part.take, Delivery::finish(audio, rate)); stored.failed()) {
            written = stored;
            return;
        }
        part.singing.target.deleteFile();
        part.singing.target.withFileExtension("json").deleteFile();
        deliver(part, false);
        const std::scoped_lock guard(lock);
        if (info && info->workSeconds > 0.0)
            stepSeconds = info->workSeconds;
    });
    return rendered.failed() ? rendered : written;
}

} // namespace sonarium
