#include "project/FactoryContent.h"
#include "ui/layouts/MainWindow.h"

namespace sonarium {

/** Options for automated checks; see docs/TESTING.md. A plain argument is a project to open. */
struct Options {
    explicit Options(const juce::StringArray& args) {
        for (int i = 0; i < args.size(); ++i) {
            const auto a = args[i].unquoted();
            const auto next = [&] { return ++i < args.size() ? args[i].unquoted() : juce::String(); };
            if (a == "--screenshot") screenshot = next();
            else if (a == "--size") size = next();
            else if (a == "--show") show = juce::StringArray::fromTokens(next(), ",", "");
            else if (a == "--edit") edit = next();
            else if (a == "--dark") dark = true;
            else if (a == "--light") dark = false;
            else if (a == "--aero") aero = next() != "off";
            else if (a == "--demo") demo = true;
            else if (a == "--silent") silent = true;
            else if (a == "--play") play = true;
            else if (a == "--exit-after") exitAfter = next().getIntValue();
            else if (a == "--report") report = next();
            else if (! a.startsWith("--")) project = juce::File::getCurrentWorkingDirectory().getChildFile(a);
        }
    }
    juce::String screenshot, size = "1536x820", edit, report;
    juce::StringArray show;
    std::optional<bool> dark, aero;
    bool demo = false, silent = false, play = false;
    int exitAfter = 0;
    juce::File project;
};

class Application : public juce::JUCEApplication, private juce::Timer {
public:
    const juce::String getApplicationName() override { return "Sonarium"; }
    const juce::String getApplicationVersion() override { return SONARIUM_VERSION; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String&) override {
        const Options options(getCommandLineParameterArray());
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        FactoryContent::unpack();
        session = std::make_unique<Session>();
        auto& prefs = session->preferences();
        look.setTheme(Theme::create(options.dark.value_or(prefs.dark()), options.aero.value_or(prefs.aero()), prefs.accentHue()));

        if (options.screenshot.isNotEmpty()) {
            prepareScreenshot(options);
            juce::Timer::callAfterDelay(400, [this, options] { // lists and trees lay themselves out in the message loop
                setApplicationReturnValue(takeScreenshot(options) ? 0 : 1);
                quit();
            });
            return;
        }
        if (options.silent)
            session->audio().setSilent(true);
        window = std::make_unique<MainWindow>(*session, look);
        window->setVisible(true);
        const auto saved = prefs.values().getXmlValue("audioDevice");
        if (const auto error = session->audio().open(saved.get()); error.isNotEmpty())
            session->post("No sound: " + error, true);
        if (options.demo)
            session->openDemo();
        else if (options.project.existsAsFile())
            window->contents().openProjectFile(options.project);
        window->contents().offerRecovery();
        if (options.play) {
            session->setSongMode(true);
            session->togglePlay();
        }
        if (options.exitAfter > 0) {
            reportFile = options.report;
            startTimer(options.exitAfter * 1000);
        }
    }

    void shutdown() override {
        if (session != nullptr)
            session->audio().close();
        window.reset();
        session.reset();
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }

    void systemRequestedQuit() override {
        if (window != nullptr)
            window->closeButtonPressed();
        else
            quit();
    }

    void anotherInstanceStarted(const juce::String&) override {}

private:
    void timerCallback() override {
        auto& devices = session->audio().devices();
        if (reportFile.isNotEmpty()) {
            auto* device = devices.getCurrentAudioDevice();
            juce::File(reportFile).replaceWithText("device: " + (device != nullptr ? device->getName() + ", " + juce::String(device->getCurrentSampleRate()) + " Hz, " + juce::String(device->getCurrentBufferSizeSamples()) + " samples" : juce::String("none"))
                                                   + "\ndropouts: " + juce::String(devices.getXRunCount()) + "\ncpu: " + juce::String(devices.getCpuUsage() * 100.0, 2) + "%\nposition: " + juce::String(session->position()) + "\n");
        }
        quit();
    }

    /** Sets up the real window without showing it. */
    void prepareScreenshot(const Options& o) {
        if (o.demo)
            session->openDemo();
        else if (o.project.existsAsFile())
            session->open(o.project);
        window = std::make_unique<MainWindow>(*session, look, false);
        const auto parts = juce::StringArray::fromTokens(o.size, "x", "");
        window->setBounds(0, 0, parts[0].getIntValue(), parts[1].getIntValue());
        auto& contents = window->contents();
        const std::pair<const char*, PanelType> names[] = { { "browser", PanelType::browser }, { "rack", PanelType::channelRack }, { "piano", PanelType::pianoRoll }, { "playlist", PanelType::playlist }, { "mixer", PanelType::mixer } };
        if (! o.show.isEmpty())
            for (const auto& [name, type] : names)
                contents.setPanelVisible(type, o.show.contains(name) || o.show.contains(juce::String(name) + "!"));
        for (const auto& [name, type] : names)
            if (o.show.contains(juce::String(name) + "!")) // maximised
                contents.windowFor(type)->setSnap(PanelWindow::Snap::maximised);
        if (o.show.contains("settings")) contents.perform(app::settings);
        if (o.show.contains("shortcuts")) contents.perform(app::shortcuts);
        if (o.show.contains("export")) contents.perform(app::exportAudio);
        if (o.show.contains("about")) contents.perform(app::about);
        for (const auto& c : session->project().channels)
            if (o.edit.isNotEmpty() && c.name.containsIgnoreCase(o.edit))
                contents.editDevice(c.instrument.id);
        for (const auto& t : session->project().mixer)
            for (const auto& e : t.effects)
                if (o.edit.isNotEmpty() && e.type == o.edit)
                    contents.editDevice(e.id);
        for (const auto& s : session->project().samples)
            session->samples().getNow(s.path);
    }

    bool takeScreenshot(const Options& o) {
        for (int i = 0; i < 40; ++i) // let scrolling and meters settle
            window->contents().runFrame();
        const auto image = window->createComponentSnapshot(window->getLocalBounds(), true, 1.25f);
        juce::File target(juce::File::getCurrentWorkingDirectory().getChildFile(o.screenshot));
        target.deleteFile();
        juce::FileOutputStream stream(target);
        return stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream);
    }

    AeroLookAndFeel look;
    std::unique_ptr<Session> session;
    std::unique_ptr<MainWindow> window;
    juce::String reportFile;
};

} // namespace sonarium

START_JUCE_APPLICATION(sonarium::Application)
