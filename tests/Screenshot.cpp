#include "TestSupport.h"

#include "modules/playlist/ClipSettings.h"
#include "ui/layouts/MainWindow.h"

/** SonariumTests --screenshot <png> [options] draws the real window to a file; see docs/TESTING.md. */
namespace sonarium::test {

static bool writePng(const juce::Image& image, const juce::String& path) {
    const auto target = juce::File::getCurrentWorkingDirectory().getChildFile(path);
    target.deleteFile();
    juce::FileOutputStream stream(target);
    return stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream);
}

bool writeIcon(const juce::String& path) { // assets/icon.png is made with this
    juce::Image image(juce::Image::ARGB, 512, 512, true);
    juce::Graphics g(image);
    icons::drawLogo(g, { 0.0f, 0.0f, 512.0f, 512.0f });
    return writePng(image, path);
}

bool takeScreenshot(const juce::StringArray& args) {
    juce::String target, size = "1536x820", edit;
    juce::StringArray show;
    bool dark = false, aero = true, black = false, demo = false;
    juce::File project;
    for (int i = 0; i < args.size(); ++i) {
        const auto next = [&] { return ++i < args.size() ? args[i] : juce::String(); };
        const auto a = args[i];
        if (a == "--screenshot") target = next();
        else if (a == "--size") size = next();
        else if (a == "--show") show = juce::StringArray::fromTokens(next(), ",", "");
        else if (a == "--edit") edit = next();
        else if (a == "--dark") dark = true;
        else if (a == "--black") black = true;
        else if (a == "--aero") aero = next() != "off";
        else if (a == "--demo") demo = true;
        else project = juce::File::getCurrentWorkingDirectory().getChildFile(a);
    }
    AeroLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    look.setTheme(black ? Theme::createBlack(200) : Theme::create(dark, aero, 200));
    bool written = false;
    {
        sonarium::Session session;
        if (demo)
            session.openDemo();
        else if (project.existsAsFile())
            session.open(project);
        MainWindow window(session, look, false);
        std::unique_ptr<juce::Component> clipSettings;
        window.setBounds(0, 0, size.upToFirstOccurrenceOf("x", false, false).getIntValue(), size.fromFirstOccurrenceOf("x", false, false).getIntValue());
        auto& contents = window.contents();
        const std::pair<const char*, PanelType> names[] = { { "browser", PanelType::browser }, { "rack", PanelType::channelRack }, { "piano", PanelType::pianoRoll },
                                                            { "playlist", PanelType::playlist }, { "mixer", PanelType::mixer }, { "vocals", PanelType::vocals } };
        if (! show.isEmpty())
            for (const auto& [name, type] : names)
                contents.setPanelVisible(type, show.contains(name) || show.contains(juce::String(name) + "!"));
        for (const auto& [name, type] : names)
            if (show.contains(juce::String(name) + "!"))
                contents.windowFor(type)->setSnap(PanelWindow::Snap::maximised);
        const std::pair<const char*, int> dialogs[] = { { "settings", app::settings }, { "shortcuts", app::shortcuts }, { "export", app::exportAudio }, { "about", app::about }, { "guide", app::guide }, { "plugins", app::scanPlugins }, { "engines", app::vocalSettings } };
        for (const auto& [name, command] : dialogs)
            if (show.contains(name))
                contents.perform(command);
        if (const auto* type = findDeviceType(edit); type != nullptr && type->kind == DeviceType::Kind::instrument)
            session.run("channel.add", makeArgs({ { "instrument", edit }, { "name", edit } }));
        for (const auto& c : session.project().channels)
            if (edit.isNotEmpty() && c.name.containsIgnoreCase(edit))
                contents.editDevice(c.instrument.id);
        for (const auto& t : session.project().mixer)
            for (const auto& e : t.effects)
                if (edit.isNotEmpty() && e.type == edit)
                    contents.editDevice(e.id);
        for (const auto& s : session.project().samples)
            session.samples().getNow(s.path);
        if (show.contains("markers"))
            for (const auto& [bar, name] : { std::pair<int, const char*> { 0, "Intro" }, { 8, "Verse" }, { 16, "Chorus" } })
                session.run("marker.add", makeArgs({ { "tick", bar * session.project().ticksPerBar() }, { "name", name } }));
        if (show.contains("looped")) {
            const auto channel = session.run("channel.add", makeArgs({ { "instrument", "sampler" }, { "sample", "factory:Melodic/Choir Air C5.wav" } })).id();
            const auto device = session.project().findChannel(channel)->instrument.id;
            session.run("device.set", makeArgs({ { "device", device }, { "params", makeArgs({ { "loop", 1 }, { "start", 0.05 }, { "loopStart", 0.35 }, { "end", 0.8 } }) } }));
            session.samples().getNow("factory:Melodic/Choir Air C5.wav");
            contents.editDevice(device);
        }
        if (show.contains("slicer")) {
            session.sliceFile("factory:Nature/Wind Chimes.wav");
            contents.editDevice(session.project().channels.back().instrument.id);
        }
        if (show.contains("sends")) {
            const auto& mixer = session.project().mixer;
            session.selectMixerTrack(mixer[2].id);
            session.run("mixer.send", makeArgs({ { "track", mixer[2].id }, { "target", mixer[4].id }, { "amount", 0.5 } }));
        }
        if (show.contains("clip")) // the settings of the first audio clip, on top of the playlist
            for (const auto& c : *session.project().clips)
                if (c.kind == ClipKind::audio) {
                    juce::Array<juce::var> list { makeArgs({ { "id", c.id }, { "fadeIn", c.length / 6 }, { "fadeOut", c.length / 4 }, { "tempo", 100 } }) };
                    session.run("clips.set", makeArgs({ { "clips", list } }));
                    clipSettings = createClipSettings(session, c.id);
                    contents.addAndMakeVisible(*clipSettings);
                    clipSettings->setTopLeftPosition(700, 420);
                    break;
                }
        std::optional<InstalledEngines> engines;
        if (show.contains("rendering")) { // with SONARIUM_VOCALS
            engines.emplace();
            std::vector<Id> phrases;
            for (const auto& v : session.project().vocals)
                for (const auto& x : *v.phrases)
                    phrases.push_back(x.id);
            session.renderVocals(phrases);
            runMessages(12000);
        }
        runMessages(400); // lists and trees lay themselves out later
        auto& engine = session.audioEngine();
        juce::AudioBuffer<float> block(2, 1024);
        if (show.contains("playing")) {
            engine.prepare(48000.0);
            engine.play();
        }
        for (int i = 0; i < (show.contains("playing") ? 150 : 40); ++i) { // let scrolling and meters settle
            if (show.contains("playing"))
                engine.process(block.getArrayOfWritePointers(), 2, block.getNumSamples());
            contents.runFrame();
        }
        written = writePng(window.createComponentSnapshot(window.getLocalBounds(), true, 1.25f), target);
    }
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    return written;
}

} // namespace sonarium::test
