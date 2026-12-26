#include "TestSupport.h"

#include "app/Session.h"
#include "project/ProjectSerializer.h"
#include "ui/layouts/MainWindow.h"

#include <iostream>

namespace sonarium::test {

static double milliseconds(int repeats, const std::function<void()>& work) {
    const auto start = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < repeats; ++i)
        work();
    return (juce::Time::getMillisecondCounterHiRes() - start) / repeats;
}

/** A project far larger than most songs: 80 channels, 40 patterns, 60 tracks, 6000 clips, 40 inserts. */
static void fill(sonarium::Session& s) {
    juce::Random random(1);
    s.newProject(false);
    const auto& p = s.project();
    const auto run = [&](const char* name, const juce::var& args) { return s.run(name, args).id(); };
    std::vector<Id> inserts, channels, patterns, tracks;
    const juce::StringArray effects { "eq", "compressor", "reverb", "delay", "chorus" };
    for (int i = 0; i < 40; ++i) {
        inserts.push_back(run("mixer.add", makeArgs({ { "name", "Insert " + juce::String(i) } })));
        for (int e = 0; e < 3; ++e)
            run("effect.add", makeArgs({ { "track", inserts.back() }, { "type", effects[random.nextInt(effects.size())] } }));
    }
    for (int i = 0; i < 80; ++i) {
        const auto args = i % 4 == 0 ? makeArgs({ { "instrument", i % 8 == 0 ? "synth" : "fm" } })
                                     : makeArgs({ { "instrument", "sampler" }, { "sample", "factory:Drums/Kick Deep.wav" } });
        channels.push_back(run("channel.add", args));
        run("channel.set", makeArgs({ { "channel", channels.back() }, { "mixerTrack", inserts[(size_t) i % inserts.size()] } }));
    }
    for (int i = 0; i < 40; ++i) {
        patterns.push_back(run("pattern.add", makeArgs({ { "steps", 64 } })));
        for (int c = 0; c < 8; ++c) {
            juce::Array<juce::var> notes;
            for (int n = 0; n < 32; ++n)
                notes.add(makeArgs({ { "start", n * 480 }, { "length", 240 }, { "key", 48 + random.nextInt(24) } }));
            run("notes.add", makeArgs({ { "pattern", patterns.back() }, { "channel", channels[(size_t) ((i * 8 + c) % 80)] }, { "notes", notes } }));
        }
    }
    while (p.tracks.size() < 60)
        run("track.add", {});
    for (const auto& t : p.tracks)
        tracks.push_back(t.id);
    juce::Array<juce::var> clips;
    for (int i = 0; i < 6000; ++i)
        clips.add(makeArgs({ { "kind", "pattern" }, { "source", patterns[(size_t) random.nextInt((int) patterns.size())] }, { "track", tracks[(size_t) i % tracks.size()] },
                             { "start", i / 60 * 3840 }, { "length", 3840 } }));
    run("clips.add", makeArgs({ { "clips", clips } }));
}

/** What each built-in device costs, as a share of one processor core. */
static void printDevices() {
    constexpr int size = 256, blocks = 4 * 48000 / size;
    juce::Random random(1);
    juce::AudioBuffer<float> block(2, size), noise(2, size);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < size; ++i)
            noise.setSample(c, i, 0.3f * (random.nextFloat() * 2.0f - 1.0f));
    SampleData sample;
    sample.sampleRate = 48000.0;
    sample.audio.setSize(2, 48000 * 6);
    sample.audio.clear();
    for (const auto& type : deviceTypes()) {
        const auto params = type.defaults();
        const ProcessContext context { params, &sample, 120.0, 0.0, true };
        std::function<void(bool)> work;
        std::unique_ptr<Instrument> instrument;
        std::unique_ptr<Effect> effect;
        if (type.kind == DeviceType::Kind::instrument && (instrument = createInstrument(type.id)) != nullptr) {
            instrument->prepare(48000.0);
            work = [&](bool first) {
                std::vector<NoteEvent> chord;
                for (int k = 0; first && k < 8; ++k)
                    chord.push_back({ 0, true, 48 + k * 3, 0.8f, k + 1 });
                block.clear();
                instrument->process(block, size, chord, context);
            };
        } else if (type.kind == DeviceType::Kind::effect && (effect = createEffect(type.id)) != nullptr) {
            effect->prepare(48000.0);
            work = [&](bool) {
                block.makeCopyOf(noise, true);
                effect->process(block, size, context);
            };
        }
        if (work == nullptr)
            continue;
        bool first = true;
        const double ms = milliseconds(blocks, [&] { work(std::exchange(first, false)); });
        std::cout << (type.name + (type.kind == DeviceType::Kind::instrument ? ", 8 voices" : "")).paddedRight(' ', 44) << juce::String(ms / (size / 48.0) * 100.0, 2) << " %" << std::endl;
    }
}

/** Prints how long usual actions take in a very large project. */
void printSpeed() {
    const juce::ScopedNoDenormals noDenormals;
    printDevices();
    AeroLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    look.setTheme(Theme::create(false, true, 200));
    {
        sonarium::Session s;
        const auto line = [](const juce::String& name, double ms) { std::cout << name.paddedRight(' ', 44) << juce::String(ms, 2) << " ms" << std::endl; };
        line("Building the project", milliseconds(1, [&] { fill(s); }));
        const auto channel = s.project().channels.front().id, pattern = s.project().patterns.back().id;
        const auto clip = s.project().clips->front().id;
        for (const auto& sample : s.project().samples)
            s.samples().getNow(sample.path);
        float value = 0.1f;
        const auto edits = [&](const juce::String& where) {
            line("Volume change, " + where, milliseconds(50, [&] { s.run("channel.set", makeArgs({ { "channel", channel }, { "volume", value = value > 0.9f ? 0.1f : value + 0.01f } }), "drag"); }));
            line("New note, " + where, milliseconds(50, [&] { s.run("notes.add", makeArgs({ { "pattern", pattern }, { "channel", channel }, { "notes", juce::Array<juce::var> { makeArgs({ { "start", 0 }, { "length", 240 }, { "key", 60 } }) } } })); }));
            int start = 0;
            line("Moving a clip, " + where, milliseconds(50, [&] { s.run("clips.set", makeArgs({ { "clips", juce::Array<juce::var> { makeArgs({ { "id", clip }, { "start", start += 240 } }) } } }), "move"); }));
            line("Undo, " + where, milliseconds(20, [&] { s.undo(); }));
        };
        edits("no window");
        juce::String text;
        line("Writing the file", milliseconds(3, [&] { text = juce::JSON::toString(ProjectSerializer::toVar(s.project())); }));
        line("Reading the file", milliseconds(3, [&] { Project p; ProjectSerializer::fromVar(juce::JSON::parse(text), p); }));
        std::cout << "File size " << text.length() / 1024 << " KB" << std::endl;

        auto& engine = s.audioEngine();
        engine.prepare(48000.0);
        s.setSongMode(true);
        engine.play();
        juce::AudioBuffer<float> block(2, 480);
        double worst = 0.0;
        const double average = milliseconds(1000, [&] { worst = std::max(worst, milliseconds(1, [&] { engine.process(block.getArrayOfWritePointers(), 2, 480); })); });
        line("Engine, 10 ms of sound", average);
        line("Engine, slowest block", worst);

        MainWindow window(s, look, false);
        window.setBounds(0, 0, 1536, 820);
        auto& main = window.contents();
        edits("all panels open");
        const std::pair<const char*, PanelType> panels[] = { { "Channel rack", PanelType::channelRack }, { "Piano roll", PanelType::pianoRoll }, { "Playlist", PanelType::playlist }, { "Mixer", PanelType::mixer }, { "Vocals", PanelType::vocals } };
        for (const auto& [name, type] : panels) {
            for (const auto& other : panels)
                main.setPanelVisible(other.second, other.second == type);
            main.windowFor(type)->setSnap(PanelWindow::Snap::maximised);
            main.runFrame();
            juce::Image image(juce::Image::ARGB, 1536, 820, true, juce::SoftwareImageType());
            line(juce::String("Drawing everything, ") + name, milliseconds(10, [&] { juce::Graphics g(image); window.paintEntireComponent(g, true); }));
            line(juce::String("A frame while playing, ") + name, milliseconds(50, [&] { engine.process(block.getArrayOfWritePointers(), 2, 480); main.runFrame(); }));
        }
    }
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

} // namespace sonarium::test
