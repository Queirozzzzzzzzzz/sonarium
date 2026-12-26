#include "project/FactoryContent.h"
#include "ui/layouts/MainWindow.h"

namespace sonarium {

/** Options for automated checks; see docs/TESTING.md. A plain argument is a project to open. */
struct Options {
    explicit Options(const juce::StringArray& args) {
        for (int i = 0; i < args.size(); ++i) {
            const auto a = args[i].unquoted();
            const auto next = [&] { return ++i < args.size() ? args[i].unquoted() : juce::String(); };
            if (a == "--demo") demo = true;
            else if (a == "--silent") silent = true;
            else if (a == "--play") play = true;
            else if (a == "--exit-after") exitAfter = next().getIntValue();
            else if (a == "--report") report = next();
            else if (! a.startsWith("--")) project = juce::File::getCurrentWorkingDirectory().getChildFile(a);
        }
    }
    juce::String report;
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
        if (const auto code = PluginHost::runScanProcess(getCommandLineParameterArray())) {
            setApplicationReturnValue(*code);
            quit();
            return;
        }
        if (const auto code = Generation::runWorkerProcess(getCommandLineParameterArray())) {
            setApplicationReturnValue(*code);
            quit();
            return;
        }
        const Options options(getCommandLineParameterArray());
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        FactoryContent::unpack();
        session = std::make_unique<Session>();
        look.setTheme(Theme::from(session->preferences()));

        if (options.silent)
            session->audio().setSilent(true);
        window = std::make_unique<MainWindow>(*session, look);
        window->setVisible(true);
        if (options.demo)
            session->openDemo();
        else if (options.project.existsAsFile())
            window->contents().openProjectFile(options.project);
        window->contents().offerRecovery();
        // Some drivers take a second to start and stop everything meanwhile, so the window is drawn first
        juce::Timer::callAfterDelay(120, [play = options.play] {
            if (auto* app = dynamic_cast<Application*>(getInstance()); app != nullptr && app->session != nullptr)
                app->startAudio(play);
        });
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
    void startAudio(bool play) {
        if (auto* peer = window->getPeer())
            peer->performAnyPendingRepaintsNow();
        const auto saved = session->preferences().values().getXmlValue("audioDevice");
        if (const auto error = session->audio().open(saved.get()); error.isNotEmpty())
            session->post("No sound: " + error, true);
        if (play) {
            session->setSongMode(true);
            session->togglePlay();
        }
    }

    void timerCallback() override {
        auto& devices = session->audio().devices();
        if (reportFile.isNotEmpty()) {
            auto* device = devices.getCurrentAudioDevice();
            juce::File(reportFile).replaceWithText("device: " + (device != nullptr ? device->getName() + ", " + juce::String(device->getCurrentSampleRate()) + " Hz, " + juce::String(device->getCurrentBufferSizeSamples()) + " samples" : juce::String("none"))
                                                   + "\ndropouts: " + juce::String(devices.getXRunCount()) + "\ncpu: " + juce::String(devices.getCpuUsage() * 100.0, 2) + "%\nposition: " + juce::String(session->position()) + "\n");
        }
        quit();
    }

    AeroLookAndFeel look;
    std::unique_ptr<Session> session;
    std::unique_ptr<MainWindow> window;
    juce::String reportFile;
};

} // namespace sonarium

START_JUCE_APPLICATION(sonarium::Application)
