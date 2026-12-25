#include "TestSupport.h"

#include "app/Session.h"
#include "audio/OfflineRenderer.h"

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
    }
};
static PluginTests pluginTests;
