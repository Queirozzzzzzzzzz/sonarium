#include "TestSupport.h"

#include "app/Session.h"
#include "audio/OfflineRenderer.h"
#include "modules/plugins/PluginWindow.h"
#include "ui/layouts/MainWindow.h"

using namespace sonarium;

/** Hosting, with the plugins that -DSONARIUM_TEST_PLUGINS=ON builds. Without them only the parts that
    need no plugin run. */
struct PluginTests : juce::UnitTest {
    PluginTests() : UnitTest("Plugins", "Plugins") {}

    static bool waitForScan(PluginHost& host) {
        for (int i = 0; i < 600 && host.isScanning(); ++i)
            test::runMessages(50);
        return ! host.isScanning();
    }
    static float peakOf(sonarium::Session& s) {
        RenderOptions options;
        options.songMode = false;
        options.pattern = s.currentPattern();
        OfflineRenderer renderer(s.project(), options, s.samples(), &s.plugins().offline());
        const auto buffer = renderer.renderToBuffer();
        return buffer.getMagnitude(0, buffer.getNumSamples());
    }

    void runTest() override {
        const auto build = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory().getParentDirectory().getParentDirectory();
        const auto plugins = build.findChildFiles(juce::File::findDirectories, true, "Sonarium Test *.vst3");

        beginTest("A missing plugin keeps its place and data");
        {
            sonarium::Session s;
            s.newProject(true);
            const auto id = s.run("channel.add", makeArgs({ { "instrument", "plugin" }, { "name", "Ghost" }, { "pluginId", "VST3-none" }, { "pluginName", "Ghost" }, { "pluginState", "QUJD" } })).id();
            expectEquals(s.plugins().missing(s.project()).joinIntoString(","), juce::String("Ghost"));
            const test::TemporaryFolder folder;
            expect(s.save(folder.file("Ghost.sonarium")).wasOk());
            expect(s.open(folder.file("Ghost.sonarium")).wasOk());
            expectEquals(s.project().findChannel(id)->instrument.pluginState, juce::String("QUJD"));
        }

        beginTest("A faulty file is remembered and skipped");
        {
            sonarium::Session s;
            const test::TemporaryFolder folder;
            folder.file("Broken.vst3").replaceWithText("not a plugin");
            s.plugins().scan({ folder.folder.getFullPathName() }, false);
            expect(waitForScan(s.plugins()));
            expect(s.plugins().failedFiles().joinIntoString(",").contains("Broken.vst3"), s.plugins().scanStatus());
        }

        if (plugins.isEmpty()) {
            logMessage("The test plugins are not built, so loading plugins was not tested");
            return;
        }
        beginTest("Scan, play, change, undo, save and reopen");
        sonarium::Session s;
        s.newProject(true);
        s.plugins().scan({ build.getFullPathName() }, false);
        expect(waitForScan(s.plugins()));
        juce::PluginDescription synth, gain;
        for (const auto& d : s.plugins().installed())
            (d.isInstrument ? synth : gain) = d;
        expect(synth.name == "Sonarium Test Synth" && gain.name == "Sonarium Test Gain", s.plugins().scanStatus());
        if (synth.name.isEmpty() || gain.name.isEmpty())
            return;

        const auto channel = s.run("channel.add", makeArgs({ { "instrument", "plugin" }, { "name", "S" }, { "pluginId", synth.createIdentifierString() }, { "pluginName", synth.name } })).id();
        s.run("notes.add", makeArgs({ { "pattern", s.currentPattern() }, { "channel", channel }, { "notes", juce::Array<juce::var> {
            makeArgs({ { "start", 0 }, { "length", 480 }, { "key", 69 } }) } } }));
        const float quiet = peakOf(s);
        expect(quiet > 0.05f, "the instrument sounds");

        for (const float pitch : { 0.0f, 2.0f, -1.0f }) {
            s.run("channel.set", makeArgs({ { "channel", channel }, { "pitch", pitch } }));
            RenderOptions options;
            options.songMode = false;
            options.pattern = s.currentPattern();
            const auto audio = OfflineRenderer(s.project(), options, s.samples(), &s.plugins().offline()).renderToBuffer();
            int crossings = 0;
            for (int i = 2001; i <= 2000 + 4410; ++i) // a tenth of a second
                crossings += audio.getSample(0, i - 1) < 0.0f && audio.getSample(0, i) >= 0.0f;
            expectWithinAbsoluteError((float) crossings, 44.0f * std::pow(2.0f, pitch / 12.0f), 1.1f, "plugins follow the pitch of their channel");
        }
        s.run("channel.set", makeArgs({ { "channel", channel }, { "pitch", 0.0 } }));

        // Another channel of its cut group ends its note
        const auto held = s.run("pattern.add", makeArgs({ { "name", "Held" }, { "steps", 16 } })).id();
        const auto hat = s.run("channel.add", makeArgs({ { "instrument", "synth" }, { "name", "Hat" } })).id();
        const auto note = [&](Id c, int start, int length) {
            const auto done = s.run("notes.add", makeArgs({ { "pattern", held }, { "channel", c }, { "notes", juce::Array<juce::var> { makeArgs({ { "start", start }, { "length", length }, { "key", 69 } }) } } }));
            expect(done.ok(), done.error());
        };
        note(channel, 0, 3000);
        note(hat, 960, 240);
        s.run("channel.set", makeArgs({ { "channel", hat }, { "volume", 0.0 }, { "cutGroup", 1 } }));
        const auto lateLevel = [&] {
            RenderOptions options;
            options.songMode = false;
            options.pattern = held;
            const auto audio = OfflineRenderer(s.project(), options, s.samples(), &s.plugins().offline()).renderToBuffer();
            const int beat = juce::roundToInt(60.0 / s.project().bpm * options.sampleRate);
            return audio.getMagnitude(0, beat * 3 / 2, beat);
        };
        expect(lateLevel() > 0.05f, "a plugin outside the group plays on");
        s.run("channel.set", makeArgs({ { "channel", channel }, { "cutGroup", 1 } }));
        expect(lateLevel() < 1.0e-3f, "a plugin's note is cut");

        const auto device = s.project().findChannel(channel)->instrument.id;
        const auto live = s.plugins().find(device);
        expect(live != nullptr);
        test::runMessages(700); // changes right after loading are the plugin's own
        live->processor().getParameters()[0]->setValueNotifyingHost(1.0f);
        test::runMessages(700);
        expect(s.project().findDevice(device)->pluginState.isNotEmpty(), "a change in the plugin reaches the project");
        const float loud = peakOf(s);
        expectWithinAbsoluteError(loud, quiet * 2.0f, 0.02f);
        s.undo();
        expectWithinAbsoluteError(peakOf(s), quiet, 0.001f);
        expectWithinAbsoluteError(live->processor().getParameters()[0]->getValue(), 0.5f, 0.001f);
        test::runMessages(700);
        s.redo();
        expectWithinAbsoluteError(peakOf(s), loud, 0.001f);

        const auto effect = s.run("effect.add", makeArgs({ { "track", s.project().master().id }, { "type", "plugin" }, { "pluginId", gain.createIdentifierString() }, { "pluginName", gain.name } })).id();
        expect(s.plugins().find(effect) != nullptr);
        expectWithinAbsoluteError(peakOf(s), loud * 0.5f, 0.01f);

        // Automation of a plugin's own parameter
        {
            const auto parameters = live->automatableParameters();
            expect(! parameters.empty() && parameters.front().name == "Level" && live->lastMoved() == parameters.front().index);
            const auto point = [](int tick, float value) { return makeArgs({ { "tick", tick }, { "value", value } }); };
            const auto curve = s.run("automation.add", makeArgs({ { "target", device }, { "param", parameters.front().id }, { "points", juce::Array<juce::var> { point(0, 0.25f), point(3840, 0.25f) } } }));
            expect(curve.ok(), curve.error());
            expect(! s.projectStore().project().findParam(device, "level"), "only with the prefix");
            const auto track = s.project().tracks[0].id, other = s.project().tracks[1].id;
            s.run("clips.add", makeArgs({ { "clips", juce::Array<juce::var> {
                makeArgs({ { "kind", "pattern" }, { "source", s.currentPattern() }, { "track", track }, { "start", 0 } }),
                makeArgs({ { "kind", "automation" }, { "source", curve.id() }, { "track", other }, { "start", 0 } }) } } }));
            RenderOptions options;
            OfflineRenderer renderer(s.project(), options, s.samples(), &s.plugins().offline());
            const auto buffer = renderer.renderToBuffer();
            // Loud is level 1 through the gain effect's 0.5; the first block may still use the old value
            expectWithinAbsoluteError(buffer.getMagnitude(2048, 8192), loud * 0.5f * 0.25f, 0.01f);
            // Playing the automation live does not create undo steps
            auto& engine = s.audioEngine();
            engine.prepare(48000.0);
            s.setSongMode(true);
            engine.seek(0);
            engine.play();
            juce::AudioBuffer<float> out(2, 512);
            const auto label = s.projectStore().undoLabel();
            const auto revision = s.projectStore().currentRevision();
            for (int i = 0; i < 40; ++i) {
                engine.process(out.getArrayOfWritePointers(), 2, 512);
                test::runMessages(20);
            }
            expectWithinAbsoluteError(live->parameterValue(0), 0.25f, 0.01f);
            expect(s.projectStore().currentRevision() == revision && s.projectStore().undoLabel() == label, "automation is not an edit");
            engine.stop();
            s.setSongMode(false);
            s.run("automation.remove", makeArgs({ { "automation", curve.id() } }));
            live->processor().getParameters()[0]->setValueNotifyingHost(1.0f);
            engine.process(out.getArrayOfWritePointers(), 2, 512);
            test::runMessages(700);
        }

        const auto stateBefore = s.project().findDevice(device)->pluginState;
        live->processor().getParameters()[0]->setValueNotifyingHost(0.9f);
        s.undo(); // at once: takes back the knob, not the step before it
        expectEquals(s.project().findDevice(device)->pluginState, stateBefore);
        test::runMessages(700);

        const test::TemporaryFolder folder;
        expect(s.save(folder.file("P.sonarium")).wasOk());
        s.newProject(true);
        expect(s.plugins().find(device) == nullptr);
        expect(s.open(folder.file("P.sonarium")).wasOk());
        expect(s.plugins().missing(s.project()).isEmpty());
        expectWithinAbsoluteError(peakOf(s), loud * 0.5f, 0.01f);

        // A project from another computer, where the file lies elsewhere
        const auto moved = "VST3-" + synth.name + "-1234abcd-" + juce::String::toHexString(synth.uniqueId);
        const auto foreign = s.run("channel.add", makeArgs({ { "instrument", "plugin" }, { "pluginId", moved }, { "pluginName", synth.name } })).id();
        expect(s.plugins().find(s.project().findChannel(foreign)->instrument.id) != nullptr, "found by its own number");
        expect(s.plugins().notInstalled(s.project()).isEmpty());
        s.undo();

        // Live playback, then a new sample rate
        auto& engine = s.audioEngine();
        for (double rate : { 48000.0, 44100.0 }) {
            engine.prepare(rate);
            s.playNote(channel, 60, 0.8f, true);
            juce::AudioBuffer<float> out(2, 512);
            float peak = 0.0f;
            for (int i = 0; i < 20; ++i) {
                engine.process(out.getArrayOfWritePointers(), 2, 512);
                peak = juce::jmax(peak, out.getMagnitude(0, 512));
            }
            expectGreaterThan(peak, 0.05f);
        }

        beginTest("A plugin opens in a window of its own and closes with its channel");
        AeroLookAndFeel look;
        look.setTheme(Theme::create(false, true, 200));
        const auto windows = [] {
            int count = 0;
            for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
                if (auto* w = dynamic_cast<PluginWindow*>(juce::TopLevelWindow::getTopLevelWindow(i)))
                    count += w->isVisible() && w->getContentComponent() != nullptr && w->getContentComponent()->getWidth() > 50;
            return count;
        };
        {
            MainWindow window(s, look, false);
            window.setBounds(0, 0, 1536, 820);
            window.contents().editDevice(device);
            expectEquals(windows(), 1, "at once");
            test::runMessages(1000);
            expectEquals(windows(), 1, "after a second");
            s.run("channel.remove", makeArgs({ { "channel", channel } }));
            test::runMessages(50);
            expectEquals(windows(), 0, "closed with the channel");
        }
    }
};
static PluginTests pluginTests;
