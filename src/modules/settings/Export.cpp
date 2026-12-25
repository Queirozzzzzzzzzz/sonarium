#include "audio/AudioExport.h"
#include "modules/Panels.h"
#include "ui/components/Controls.h"

namespace sonarium {
namespace {

/** Renders to files in the background, so the project stays usable meanwhile. */
class Export : public Panel, private juce::Timer {
public:
    explicit Export(Shell& s) : Panel(s) {
        setName("Export audio");
        source.addItem("Whole song", 1);
        source.addItem("Current pattern", 2);
        source.setSelectedId(session.songMode() || session.project().songLength() > 0 ? 1 : 2, juce::dontSendNotification);
        int id = 1;
        for (const auto f : AudioExport::availableFormats())
            format.addItem(AudioExport::nameFor(f), id++);
        auto& values = session.preferences().values();
        format.setSelectedId(juce::jlimit(1, format.getNumItems(), values.getIntValue("exportFormat", 2)), juce::dontSendNotification);
        for (int hz : { 44100, 48000, 88200, 96000 })
            rate.addItem(juce::String(hz) + " Hz", hz);
        rate.setSelectedId(values.getIntValue("exportRate", 44100), juce::dontSendNotification);
        stems.setTooltip("Writes the output of each mixer track to its own file");
        start.onClick = [this] { chooseTarget(); };
        cancel.onClick = [this] { cancelled = true; };
        show.onClick = [this] { if (! files.empty()) files.front().revealToUser(); };
        status.setFont(Theme::font(12.0f));
        int row = 0;
        for (auto* l : { &sourceLabel, &formatLabel, &rateLabel }) {
            static const char* const names[] = { "What", "Format", "Sample rate" };
            l->setText(names[row++], juce::dontSendNotification);
            l->setFont(Theme::font(12.0f));
            addAndMakeVisible(*l);
        }
        for (auto* c : std::initializer_list<juce::Component*> { &source, &format, &rate, &stems, &start, &status })
            addAndMakeVisible(*c);
        for (auto* c : std::initializer_list<juce::Component*> { &bar, &cancel, &show })
            addChildComponent(*c);
        setSize(360, 212);
    }
    ~Export() override {
        cancelled = true;
        pool.removeAllJobs(false, 20000);
    }

    void paint(juce::Graphics& g) override {
        const auto& t = theme();
        g.fillAll(t.surface);
        g.setColour(t.surfaceSunken);
        g.fillRect(getLocalBounds().removeFromBottom(44));
        g.setColour(t.line);
        g.fillRect(0, getHeight() - 44, getWidth(), 1);
    }
    void resized() override {
        auto r = getLocalBounds().reduced(16, 12);
        auto buttons = r.removeFromBottom(26);
        start.setBounds(buttons.removeFromRight(96));
        cancel.setBounds(start.getBounds());
        buttons.removeFromRight(8);
        show.setBounds(buttons.removeFromLeft(130));
        r.removeFromBottom(14);
        const auto line = [&](juce::Label& label, juce::Component& c) {
            auto row = r.removeFromTop(24);
            label.setBounds(row.removeFromLeft(96));
            c.setBounds(row);
            r.removeFromTop(5);
        };
        line(sourceLabel, source);
        line(formatLabel, format);
        line(rateLabel, rate);
        stems.setBounds(r.removeFromTop(24).withTrimmedLeft(94));
        status.setBounds(r.removeFromTop(22));
        bar.setBounds(status.getBounds().reduced(0, 2));
    }

private:
    void chooseTarget() {
        const auto chosen = AudioExport::availableFormats()[(size_t) (format.getSelectedId() - 1)];
        const auto extension = AudioExport::extensionFor(chosen);
        const juce::File last(session.preferences().values().getValue("exportFolder"));
        const auto folder = last.isDirectory() ? last : juce::File::getSpecialLocation(juce::File::userMusicDirectory);
        chooser = std::make_unique<juce::FileChooser>("Export audio", folder.getChildFile(juce::File::createLegalFileName(session.displayName()) + extension), "*" + extension);
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                             [this, chosen, extension](const juce::FileChooser& c) { if (c.getResult() != juce::File()) begin(c.getResult().withFileExtension(extension), chosen); });
    }

    void begin(const juce::File& target, ExportOptions::Format chosen) {
        auto& values = session.preferences().values();
        values.setValue("exportFormat", format.getSelectedId());
        values.setValue("exportRate", rate.getSelectedId());
        values.setValue("exportFolder", target.getParentDirectory().getFullPathName());
        ExportOptions options;
        options.format = chosen;
        options.stems = stems.getToggleState();
        options.render.sampleRate = rate.getSelectedId();
        options.render.songMode = source.getSelectedId() == 1;
        options.render.pattern = session.currentPattern();
        if (options.render.songMode && session.project().songLength() == 0) {
            finished("The song is empty: place clips in the playlist, or export the pattern", true);
            return;
        }
        progress = 0.0;
        shownProgress = 0.0;
        cancelled = false;
        done = false;
        session.storePluginStates();
        job = std::make_unique<AudioExport>(session.project(), options, target, session.samples(), &session.plugins().offline());
        pool.addJob([this, current = job.get()] { // `job` stays until `done`: plugins must be deleted on the message thread
            result = current->run([this](float p) { progress = p; return ! cancelled; });
            done = true;
        });
        setBusy(true);
        startTimerHz(20);
    }

    void timerCallback() override {
        shownProgress = progress;
        if (! done)
            return;
        stopTimer();
        files = job->files();
        job.reset();
        setBusy(false);
        if (cancelled)
            finished("Cancelled", false);
        else if (result.failed())
            finished(result.getErrorMessage(), true);
        else {
            finished(files.size() == 1 ? "Wrote " + files.front().getFileName() : "Wrote " + juce::String((int) files.size()) + " files", false);
            show.setVisible(! files.empty());
        }
    }
    void setBusy(bool busy) {
        bar.setVisible(busy);
        cancel.setVisible(busy);
        start.setVisible(! busy);
        status.setVisible(! busy);
        show.setVisible(false);
        for (auto* c : std::initializer_list<juce::Component*> { &source, &format, &rate, &stems })
            c->setEnabled(! busy);
    }
    void finished(const juce::String& text, bool failed) {
        status.setText(text, juce::dontSendNotification);
        status.setColour(juce::Label::textColourId, failed ? theme().danger : theme().text);
    }

    juce::Label sourceLabel, formatLabel, rateLabel, status;
    juce::ComboBox source, format, rate;
    juce::ToggleButton stems { "One file per mixer track (stems)" };
    juce::TextButton start { "Export..." }, cancel { "Cancel" }, show { "Show in Explorer" };
    double shownProgress = 0.0;
    juce::ProgressBar bar { shownProgress };
    std::atomic<double> progress { 0.0 };
    std::atomic<bool> cancelled { false }, done { false };
    juce::Result result = juce::Result::ok();
    std::unique_ptr<AudioExport> job;
    std::vector<juce::File> files;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ThreadPool pool { juce::ThreadPoolOptions {}.withThreadName("Export").withNumberOfThreads(1) }; // last, so it ends first
};

} // namespace

std::unique_ptr<Panel> createExport(Shell& s) { return std::make_unique<Export>(s); }

} // namespace sonarium
