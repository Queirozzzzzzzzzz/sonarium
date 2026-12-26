#include "modules/Panels.h"
#include "project/FactoryContent.h"
#include "ui/components/Controls.h"
#include "vocals/Catalogue.h"
#include "vocals/Hardware.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

namespace sonarium {
namespace {

/** Small label above or beside a control. */
struct Caption : juce::Label {
    explicit Caption(const juce::String& text, bool bold = false) {
        setText(text, juce::dontSendNotification);
        setFont(Theme::font(12.0f, bold));
        setMinimumHorizontalScale(1.0f);
        setInterceptsMouseClicks(false, false);
    }
};

struct AppearancePage : juce::Component {
    explicit AppearancePage(Shell& s) : shell(s) {
        auto& prefs = s.session().preferences();
        const auto toggle = [&](juce::ToggleButton& b, int command) {
            b.setWantsKeyboardFocus(false);
            b.onClick = [this, command] { shell.commands().invokeDirectly(command, true); };
            addAndMakeVisible(b);
        };
        toggle(aero, app::aeroMode);
        toggle(dark, app::darkMode);
        toggle(black, app::blackMode);
        toggle(follow, app::followPlayback);
        follow.setToggleState(prefs.values().getBoolValue("followPlayback", true), juce::dontSendNotification);
        addAndMakeVisible(aeroText);
        addAndMakeVisible(blackText);
        for (int minutes : { 1, 2, 5, 10 })
            autosave.addItem("Every " + juce::String(minutes) + (minutes == 1 ? " minute" : " minutes"), minutes);
        autosave.setSelectedId(prefs.autosaveMinutes(), juce::dontSendNotification);
        autosave.onChange = [this] { shell.session().preferences().setAutosaveMinutes(autosave.getSelectedId()); };
        addAndMakeVisible(autosave);
        addAndMakeVisible(autosaveLabel);
        addAndMakeVisible(autosaveText);
        showTheme();
    }
    void lookAndFeelChanged() override { showTheme(); }
    void showTheme() { // one switch can change what the others mean
        const auto& t = Theme::of(shell.component());
        aero.setToggleState(t.aero, juce::dontSendNotification);
        dark.setToggleState(t.dark, juce::dontSendNotification);
        dark.setEnabled(! t.black);
        black.setToggleState(t.black, juce::dontSendNotification);
        for (auto* c : { &aeroText, &blackText, &autosaveText })
            c->setColour(juce::Label::textColourId, t.textMuted);
    }
    void resized() override {
        auto r = getLocalBounds().reduced(16, 14);
        aero.setBounds(r.removeFromTop(24));
        aeroText.setBounds(r.removeFromTop(36).withTrimmedLeft(18));
        r.removeFromTop(6);
        dark.setBounds(r.removeFromTop(24));
        r.removeFromTop(6);
        black.setBounds(r.removeFromTop(24));
        blackText.setBounds(r.removeFromTop(22).withTrimmedLeft(18));
        r.removeFromTop(6);
        follow.setBounds(r.removeFromTop(24));
        r.removeFromTop(14);
        auto line = r.removeFromTop(24);
        autosaveLabel.setBounds(line.removeFromLeft(150));
        autosave.setBounds(line.removeFromLeft(150));
        autosaveText.setBounds(r.removeFromTop(36));
    }
    Shell& shell;
    juce::ToggleButton aero { "Windows 7 Aero mode" }, dark { "Dark theme (deep ocean)" }, black { "Black theme" }, follow { "Scroll with the playhead" };
    Caption aeroText { "Windows 7 title bars, buttons, menus, scroll bars, tabs, sliders and icons. When off, Sonarium uses its own softer glass." };
    Caption blackText { "A flat, modern look in black and grey instead of glass. It is always dark." };
    Caption autosaveLabel { "Recovery copy" }, autosaveText { "Unsaved work is kept separately from your project file and offered after a crash." };
    juce::ComboBox autosave;
};

struct AudioPage : juce::Component {
    explicit AudioPage(Shell& s) : selector(s.session().audio().devices(), 0, 2, 2, 2, true, false, true, false) {
        selector.setItemHeight(23);
        view.setViewedComponent(&selector, false);
        view.setScrollBarsShown(true, false);
        addAndMakeVisible(view);
        addAndMakeVisible(note);
        note.setColour(juce::Label::textColourId, Theme::of(s.component()).textMuted);
    }
    void resized() override {
        auto r = getLocalBounds().reduced(10, 8);
        note.setBounds(r.removeFromBottom(34));
        view.setBounds(r);
        selector.setSize(view.getMaximumVisibleWidth(), juce::jmax(r.getHeight(), 380));
    }
    juce::AudioDeviceSelectorComponent selector;
    juce::Viewport view;
    Caption note { "Windows Audio (exclusive or low latency) or ASIO gives the shortest delay. An input is only needed to record audio." };
};

struct FoldersPage : juce::Component, juce::ListBoxModel {
    explicit FoldersPage(Shell& s) : shell(s) {
        folders = s.session().preferences().sampleFolders();
        list.setModel(this);
        list.setRowHeight(22);
        list.setOutlineThickness(1);
        add.onClick = [this] {
            chooser = std::make_unique<juce::FileChooser>("Choose a folder with sounds", juce::File::getSpecialLocation(juce::File::userMusicDirectory));
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this](const juce::FileChooser& c) {
                if (c.getResult().isDirectory()) {
                    folders.addIfNotAlreadyThere(c.getResult().getFullPathName(), true);
                    store();
                }
            });
        };
        remove.onClick = [this] {
            folders.remove(list.getSelectedRow());
            store();
        };
        for (auto* c : std::initializer_list<juce::Component*> { &note, &list, &add, &remove })
            addAndMakeVisible(*c);
        remove.setEnabled(false);
    }
    void store() {
        shell.session().preferences().setSampleFolders(folders);
        list.updateContent();
        list.repaint();
        shell.browserFoldersChanged();
    }
    int getNumRows() override { return folders.size(); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override {
        const auto& t = Theme::of(*this);
        const auto r = juce::Rectangle<float>(0.0f, 0.0f, (float) w, (float) h);
        if (selected)
            paint::selection(g, r, t, false);
        icons::draw(g, Icon::folder, r.withWidth(22.0f).reduced(3.0f), t);
        g.setColour(juce::File(folders[row]).isDirectory() ? t.text : t.danger);
        g.setFont(Theme::font(12.0f));
        g.drawText(folders[row], r.withTrimmedLeft(26.0f), juce::Justification::centredLeft);
    }
    void selectedRowsChanged(int row) override { remove.setEnabled(row >= 0); }
    void resized() override {
        auto r = getLocalBounds().reduced(12, 10);
        note.setBounds(r.removeFromTop(22));
        auto buttons = r.removeFromBottom(30).withTrimmedTop(6);
        add.setBounds(buttons.removeFromLeft(110));
        buttons.removeFromLeft(6);
        remove.setBounds(buttons.removeFromLeft(110));
        list.setBounds(r);
    }
    Shell& shell;
    juce::StringArray folders;
    Caption note { "Folders shown in the browser and searched for missing samples" };
    juce::ListBox list;
    juce::TextButton add { "Add folder..." }, remove { "Remove" };
    std::unique_ptr<juce::FileChooser> chooser;
};

struct PluginsPage : juce::Component, juce::ListBoxModel, juce::ChangeListener {
    explicit PluginsPage(Shell& s) : shell(s), host(s.session().plugins()) {
        list.setModel(this);
        list.setRowHeight(22);
        list.setOutlineThickness(1);
        folders = s.session().preferences().values().getValue("pluginFolders");
        scan.onClick = [this] {
            if (host.isScanning())
                host.cancelScan();
            else
                host.scan(juce::StringArray::fromLines(folders), false);
        };
        scanAll.setTooltip("Also tries files again that did not load before");
        scanAll.onClick = [this] { host.scan(juce::StringArray::fromLines(folders), true); };
        add.setTooltip("Also look in another folder");
        add.onClick = [this] {
            chooser = std::make_unique<juce::FileChooser>("Choose a folder with VST3 plugins", juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory));
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this](const juce::FileChooser& c) {
                if (! c.getResult().isDirectory())
                    return;
                auto all = juce::StringArray::fromLines(folders);
                all.addIfNotAlreadyThere(c.getResult().getFullPathName(), true);
                all.removeEmptyStrings();
                folders = all.joinIntoString("\n");
                shell.session().preferences().values().setValue("pluginFolders", folders);
                host.scan(all, false);
            });
        };
        for (auto* c : std::initializer_list<juce::Component*> { &note, &list, &scan, &scanAll, &add, &status })
            addAndMakeVisible(*c);
        host.addChangeListener(this);
        refresh();
    }
    ~PluginsPage() override { host.removeChangeListener(this); }
    void changeListenerCallback(juce::ChangeBroadcaster*) override {
        refresh();
        shell.browserFoldersChanged();
    }
    void refresh() {
        installed = host.installed();
        failed = host.failedFiles();
        const bool busy = host.isScanning();
        scan.setButtonText(busy ? "Stop" : "Scan");
        scanAll.setEnabled(! busy);
        add.setEnabled(! busy);
        status.setText(host.scanStatus(), juce::dontSendNotification);
        list.updateContent();
        list.repaint();
    }
    int getNumRows() override { return (int) installed.size() + failed.size(); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override {
        const auto& t = Theme::of(*this);
        const auto r = juce::Rectangle<float>(0.0f, 0.0f, (float) w, (float) h);
        if (selected)
            paint::selection(g, r, t, false);
        const bool works = row < (int) installed.size();
        icons::draw(g, Icon::plugin, r.withWidth(22.0f).reduced(3.0f), t);
        g.setFont(Theme::font(12.0f));
        g.setColour(works ? t.text : t.danger);
        const auto text = r.withTrimmedLeft(26.0f).withTrimmedRight(6.0f);
        const auto name = works ? installed[(size_t) row].name + "   " + installed[(size_t) row].manufacturerName : juce::File(failed[row - (int) installed.size()]).getFileName();
        g.drawText(name, text.withTrimmedRight(110.0f), juce::Justification::centredLeft);
        g.setColour(works ? t.textMuted : t.danger);
        g.drawText(! works ? "Did not load" : installed[(size_t) row].isInstrument ? "Instrument" : "Effect", text, juce::Justification::centredRight);
    }
    void paintOverChildren(juce::Graphics& g) override {
        if (getNumRows() > 0)
            return;
        g.setColour(Theme::of(*this).textMuted);
        g.setFont(Theme::font(12.0f));
        g.drawText("No plugins yet. Press Scan to look for them.", list.getBounds(), juce::Justification::centred);
    }
    void resized() override {
        auto r = getLocalBounds().reduced(12, 10);
        note.setBounds(r.removeFromTop(38));
        auto buttons = r.removeFromBottom(30).withTrimmedTop(6);
        scan.setBounds(buttons.removeFromLeft(90));
        buttons.removeFromLeft(6);
        scanAll.setBounds(buttons.removeFromLeft(90));
        buttons.removeFromLeft(6);
        add.setBounds(buttons.removeFromLeft(110));
        status.setBounds(r.removeFromBottom(24));
        list.setBounds(r);
    }
    Shell& shell;
    PluginHost& host;
    std::vector<juce::PluginDescription> installed;
    juce::StringArray failed;
    juce::String folders;
    Caption note { "VST3 instruments and effects appear in the browser and in the menus. Each file is tested in a separate process, so a faulty plugin cannot close Sonarium." };
    Caption status { {} };
    juce::ListBox list;
    juce::TextButton scan { "Scan" }, scanAll { "Scan all" }, add { "Add folder..." };
    std::unique_ptr<juce::FileChooser> chooser;
};

struct VocalsPage : juce::Component, juce::ListBoxModel {
    explicit VocalsPage(Shell& s) : shell(s) {
        const auto hardware = Hardware::detect();
        const auto gigabytes = [](juce::int64 bytes) { return juce::String((double) bytes / 1.0e9, 1) + " GB"; };
        computer.setText(hardware.processor + ", " + gigabytes(hardware.freeMemory) + " of " + gigabytes(hardware.memory) + " free\n"
                         + (hardware.graphics.isEmpty() ? juce::String("No graphics card that can help") : hardware.graphics + (hardware.sharedMemory ? ", uses the same memory" : ", " + gigabytes(hardware.videoMemory) + " usable")),
                         juce::dontSendNotification);
        const auto now = settings();
        for (int i = 0; i < VocalSettings::backendNames().size(); ++i)
            backend.addItem(VocalSettings::describe(VocalSettings::backendNames()[i]), i + 1);
        backend.setSelectedId(VocalSettings::backendNames().indexOf(now.backend) + 1, juce::dontSendNotification);
        backend.setTooltip("What does the work. Automatic takes a graphics card if it gives the same result as the processor. Projects do not depend on it");
        int id = 1;
        for (const auto* name : { "Automatic", "Draft: fastest", "Balanced", "High: slowest" })
            quality.addItem(name, id++);
        quality.setSelectedId((int) now.quality + 1, juce::dontSendNotification);
        backend.onChange = quality.onChange = [this] {
            shell.session().preferences().setVocalSettings({ VocalSettings::backendNames()[backend.getSelectedId() - 1], (VocalSettings::Quality) (quality.getSelectedId() - 1) });
        };
        list.setModel(this);
        list.setRowHeight(22);
        list.setOutlineThickness(1);
        import.setTooltip("Takes over files that you downloaded yourself. Each one is compared with its checksum first");
        import.onClick = [this] {
            chooser = std::make_unique<juce::FileChooser>("Choose downloaded files", juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads"), "*.zip;*.gguf");
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems, [this](const juce::FileChooser& c) { take(c.getResults()); });
        };
        open.onClick = [] {
            Catalogue::folder().createDirectory();
            Catalogue::folder().startAsProcess();
        };
        for (auto* c : std::initializer_list<juce::Component*> { &computer, &backendLabel, &backend, &qualityLabel, &quality, &list, &note, &import, &open, &status })
            addAndMakeVisible(*c);
    }
    ~VocalsPage() override { pool.removeAllJobs(true, 60000); }

    VocalSettings settings() const { return shell.session().preferences().vocalSettings(); }
    void take(const juce::Array<juce::File>& files) {
        if (files.isEmpty())
            return;
        import.setEnabled(false);
        status.setText("Checking " + files[0].getFileName() + "...", juce::dontSendNotification);
        pool.addJob([safe = SafePointer(this), files] { // checksums of large files take a while
            juce::StringArray messages;
            for (const auto& f : files) {
                juce::String message;
                const auto result = Catalogue::import(f, message);
                messages.add(result.failed() ? result.getErrorMessage() : message);
            }
            juce::MessageManager::callAsync([safe, text = messages.joinIntoString(". ")] {
                if (! safe)
                    return;
                safe->import.setEnabled(true);
                safe->status.setText(text, juce::dontSendNotification);
                safe->list.repaint();
            });
        });
    }
    int getNumRows() override { return (int) Catalogue::packs().size(); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override {
        if (! juce::isPositiveAndBelow(row, getNumRows()))
            return;
        const auto& t = Theme::of(*this);
        const auto r = juce::Rectangle<float>(0.0f, 0.0f, (float) w, (float) h);
        if (selected)
            paint::selection(g, r, t, false);
        const auto& p = Catalogue::packs()[(size_t) row];
        const bool there = Catalogue::isInstalled(p);
        paint::led(g, r.withWidth(22.0f).withSizeKeepingCentre(9.0f, 9.0f), t.leaf, there, t);
        g.setFont(Theme::font(12.0f));
        g.setColour(there ? t.text : t.textMuted);
        const auto text = r.withTrimmedLeft(26.0f).withTrimmedRight(6.0f);
        g.drawText(p.name, text.withTrimmedRight(170.0f), juce::Justification::centredLeft);
        g.drawText(there ? "Installed" : juce::String(juce::roundToInt((double) p.bytes() / 1.0e6)) + " MB, " + p.id, text, juce::Justification::centredRight);
    }
    juce::String getTooltipForRow(int row) override {
        if (! juce::isPositiveAndBelow(row, getNumRows()))
            return {};
        const auto& p = Catalogue::packs()[(size_t) row];
        juce::StringArray names;
        for (const auto& f : p.files)
            names.add(f.name);
        return "Licence: " + p.licence + "\nFiles: " + names.joinIntoString(", ");
    }
    void resized() override {
        auto r = getLocalBounds().reduced(12, 10);
        computer.setBounds(r.removeFromTop(36));
        r.removeFromTop(4);
        auto line = r.removeFromTop(24);
        backendLabel.setBounds(line.removeFromLeft(80));
        backend.setBounds(line.removeFromLeft(180));
        line.removeFromLeft(16);
        qualityLabel.setBounds(line.removeFromLeft(56));
        quality.setBounds(line.removeFromLeft(140));
        r.removeFromTop(8);
        auto buttons = r.removeFromBottom(30).withTrimmedTop(6);
        import.setBounds(buttons.removeFromLeft(110));
        buttons.removeFromLeft(6);
        open.setBounds(buttons.removeFromLeft(110));
        buttons.removeFromLeft(8);
        status.setBounds(buttons);
        note.setBounds(r.removeFromBottom(54));
        list.setBounds(r);
    }
    Shell& shell;
    Caption computer { {} }, backendLabel { "Calculate on" }, qualityLabel { "Quality" }, status { {} };
    Caption note { "Sonarium does not use the internet. The script install_vocals.ps1 that comes with it downloads and checks these files. Processor, Kokoro and SoulX-Singer are "
                   "enough; a graphics card is faster. Hover over a line for its licence." };
    juce::ComboBox backend, quality;
    juce::ListBox list;
    juce::TextButton import { "Import files..." }, open { "Open folder" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ThreadPool pool { juce::ThreadPoolOptions {}.withThreadName("Import").withNumberOfThreads(1) }; // last, so it ends first
};

struct ShortcutsPage : juce::Component {
    explicit ShortcutsPage(Shell& s) : editor(*s.commands().getKeyMappings(), true) { addAndMakeVisible(editor); }
    void resized() override { editor.setBounds(getLocalBounds().reduced(8, 6)); }
    juce::KeyMappingEditorComponent editor;
};

class Settings : public Panel {
public:
    Settings(Shell& s, SettingsPage page) : Panel(s) {
        setName("Settings");
        const auto clear = juce::Colours::transparentBlack;
        tabs.setTabBarDepth(28);
        tabs.addTab("Appearance", clear, new AppearancePage(s), true);
        tabs.addTab("Audio and MIDI", clear, new AudioPage(s), true);
        tabs.addTab("Sample folders", clear, new FoldersPage(s), true);
        tabs.addTab("Shortcuts", clear, new ShortcutsPage(s), true);
        tabs.addTab("Plugins", clear, new PluginsPage(s), true);
        tabs.addTab("Vocals", clear, new VocalsPage(s), true);
        tabs.setCurrentTabIndex((int) page);
        addAndMakeVisible(tabs);
        setSize(560, 430);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(theme().surfaceSunken);
        g.setColour(theme().surface);
        g.fillRect(getLocalBounds().withTrimmedTop(33));
    }
    void resized() override { tabs.setBounds(getLocalBounds().withTrimmedTop(6)); }

private:
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
};

class About : public Panel {
public:
    explicit About(Shell& s) : Panel(s) {
        setName("About Sonarium");
        setSize(420, 356);
    }
    void paint(juce::Graphics& g) override {
        const auto& t = theme();
        shell.backdrop().paint(g, getLocalBounds().withSize(1600, 900));
        g.fillAll(t.surface.withAlpha(t.dark ? 0.7f : 0.62f));
        icons::drawLogo(g, { 24.0f, 22.0f, 84.0f, 84.0f });
        g.setColour(t.text);
        g.setFont(Theme::font(25.0f));
        g.drawText("Sonarium", 126, 30, 270, 34, juce::Justification::centredLeft);
        g.setFont(Theme::font(12.0f));
        g.setColour(t.textMuted);
        g.drawText("Version " SONARIUM_VERSION, 126, 64, 270, 18, juce::Justification::centredLeft);
        g.drawText("Free, offline, and yours.", 126, 82, 270, 18, juce::Justification::centredLeft);
        g.setColour(t.text);
        g.drawFittedText("Sonarium is free software under the GNU Affero General Public License, version 3. It comes with no warranty.\n\n"
                         "Built with JUCE (AGPLv3). VST is a trademark of Steinberg Media Technologies GmbH. ASIO is a trademark and software of Steinberg Media Technologies GmbH.\n\n"
                         "The pronunciation of English words comes from the CMU Pronouncing Dictionary, copyright 1993-2015 Carnegie Mellon University (BSD licence). "
                         "Vocal engines are installed separately and have their own licences.\n\n"
                         "All sounds, artwork and the demo song are original works made for Sonarium and share its licence.",
                         24, 122, getWidth() - 48, 220, juce::Justification::topLeft, 12, 1.0f);
    }
};

/** Shows docs/GUIDE.md, which is compiled in. Knows headings, list items and bold text. */
class Guide : public Panel {
public:
    explicit Guide(Shell& s) : Panel(s) {
        setName("Guide");
        view.setViewedComponent(&page, false);
        view.setScrollBarsShown(true, false);
        addAndMakeVisible(view);
        setSize(560, 520);
    }
    void paint(juce::Graphics& g) override { g.fillAll(theme().surface); }
    void resized() override {
        view.setBounds(getLocalBounds());
        page.layout(view.getMaximumVisibleWidth(), theme());
    }
    void lookAndFeelChanged() override { resized(); }

private:
    struct Page : juce::Component {
        struct Block { juce::TextLayout text; juce::Rectangle<float> area; bool bullet; };
        std::vector<Block> blocks;

        void layout(int width, const Theme& t) {
            blocks.clear();
            float y = 12.0f;
            for (const auto& line : juce::StringArray::fromLines(FactoryContent::textAsset("GUIDE.md"))) {
                if (line.isEmpty() || line.startsWith("# "))
                    continue;
                const bool heading = line.startsWith("## "), bullet = line.startsWith("- ");
                juce::AttributedString text;
                text.setLineSpacing(2.0f);
                bool bold = heading;
                for (auto rest = heading ? line.substring(3) : bullet ? line.substring(2) : line; rest.isNotEmpty(); bold = ! bold) {
                    text.append(rest.upToFirstOccurrenceOf("**", false, false), Theme::font(heading ? 16.0f : 13.0f, bold), heading ? t.accent : t.text);
                    rest = rest.fromFirstOccurrenceOf("**", false, false);
                }
                Block block { {}, {}, bullet };
                const float x = bullet ? 30.0f : 16.0f;
                block.text.createLayout(text, (float) width - x - 16.0f);
                y += heading && ! blocks.empty() ? 12.0f : 0.0f;
                block.area = { x, y, (float) width - x - 16.0f, block.text.getHeight() };
                y += block.text.getHeight() + (heading ? 6.0f : 5.0f);
                blocks.push_back(std::move(block));
            }
            setSize(width, (int) y + 12);
            repaint();
        }
        void paint(juce::Graphics& g) override {
            const auto& t = Theme::of(*this);
            for (const auto& b : blocks) {
                if (b.bullet) {
                    g.setColour(t.accentBright);
                    g.fillEllipse(b.area.getX() - 12.0f, b.area.getY() + 6.0f, 5.0f, 5.0f);
                }
                b.text.draw(g, b.area);
            }
        }
    } page;
    juce::Viewport view;
};

} // namespace

std::unique_ptr<Panel> createGuide(Shell& s) { return std::make_unique<Guide>(s); }
std::unique_ptr<Panel> createSettings(Shell& s, SettingsPage page) { return std::make_unique<Settings>(s, page); }
std::unique_ptr<Panel> createAbout(Shell& s) { return std::make_unique<About>(s); }

} // namespace sonarium
