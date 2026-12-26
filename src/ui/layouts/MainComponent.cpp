#include "ui/layouts/MainComponent.h"

#include "modules/Panels.h"
#include "project/MidiFiles.h"
#include "project/ProjectFile.h"
#include "ui/components/Controls.h"

namespace sonarium {

using juce::File;
using juce::Rectangle;

struct MainComponent::Splitter : juce::Component {
    explicit Splitter(MainComponent& m) : main(m) { setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); }
    void paint(juce::Graphics& g) override { getLookAndFeel().drawStretchableLayoutResizerBar(g, getWidth(), getHeight(), true, isMouseOver(), isMouseButtonDown()); }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseDown(const juce::MouseEvent&) override { start = main.browserWidth; }
    void mouseDrag(const juce::MouseEvent& e) override {
        main.browserWidth = juce::jlimit(150, juce::jmax(150, main.getWidth() / 3), start + e.getEventRelativeTo(&main).getDistanceFromDragStartX());
        main.resized();
    }
    MainComponent& main;
    int start = 0;
};

MainComponent::MainComponent(Session& s, AeroLookAndFeel& l)
    : owner(s), look(l), topBar(*this, *this), browser(*this), vblank(this, [this] { onFrame(); }) {
    setOpaque(true);
    setWantsKeyboardFocus(true);
    manager.registerAllCommandsForTarget(this);
    manager.setFirstCommandTarget(this);
    if (const auto saved = owner.preferences().values().getXmlValue("shortcuts"))
        manager.getKeyMappings()->restoreFromXml(*saved);
    setApplicationCommandManagerToWatch(&manager);

    browserWidth = owner.preferences().values().getIntValue("browserWidth", 212);
    browserVisible = owner.preferences().values().getBoolValue("browserVisible", true);
    splitter = std::make_unique<Splitter>(*this);
    addAndMakeVisible(workspace);
    addAndMakeVisible(browser);
    addAndMakeVisible(*splitter);
    addAndMakeVisible(topBar);

    const std::tuple<PanelType, Icon, std::unique_ptr<Panel> (*)(Shell&)> kinds[] = {
        { PanelType::vocals, Icon::microphone, createVocals },
        { PanelType::mixer, Icon::mixer, createMixer },
        { PanelType::playlist, Icon::playlist, createPlaylist },
        { PanelType::channelRack, Icon::channelRack, createChannelRack },
        { PanelType::pianoRoll, Icon::pianoRoll, createPianoRoll },
    };
    for (const auto& [type, icon, create] : kinds) {
        auto& window = workspace.add(create(*this), icon, true);
        window.onClose = [this, t = type] { setPanelVisible(t, false); };
        window.onLayoutChanged = [this] { saveLayout(); };
        panels[type] = &window;
    }
    owner.addListener(this);
    manager.getKeyMappings()->addChangeListener(this);
    owner.audio().devices().addChangeListener(this);
    startTimer(100);
}

MainComponent::~MainComponent() {
    releaseTypedKeys();
    owner.audio().devices().removeChangeListener(this);
    manager.getKeyMappings()->removeChangeListener(this);
    owner.removeListener(this);
    setApplicationCommandManagerToWatch(nullptr);
}

void MainComponent::attachTo(juce::TopLevelWindow& window) {
    window.addKeyListener(manager.getKeyMappings());
    window.addKeyListener(this); // asked first, so that the typing keyboard wins while it is on
}

// ---- Layout ----

void MainComponent::updateBackdrop() {
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds());
    scenery.update(getLocalBounds(), display != nullptr ? (float) display->scale : 1.0f, look.theme());
}

void MainComponent::paint(juce::Graphics& g) { scenery.paint(g, getLocalBounds()); }

void MainComponent::resized() {
    if (getWidth() == 0 || getHeight() == 0)
        return;
    updateBackdrop();
    auto r = getLocalBounds();
    topBar.setBounds(r.removeFromTop(TopBar::height));
    browser.setVisible(browserVisible);
    splitter->setVisible(browserVisible);
    if (browserVisible) {
        browser.setBounds(r.removeFromLeft(browserWidth));
        splitter->setBounds(r.removeFromLeft(5));
    }
    workspace.setBounds(r);
    if (! layoutReady) {
        restoreLayout(); // saving is off until this is done
        layoutReady = true;
    }
}

void MainComponent::lookAndFeelChanged() {
    if (layoutReady)
        updateBackdrop();
    repaint();
}

void MainComponent::applyTheme() {
    look.setTheme(Theme::from(owner.preferences()));
    updateBackdrop();
    auto& desktop = juce::Desktop::getInstance();
    for (int i = desktop.getNumComponents(); --i >= 0;)
        desktop.getComponent(i)->sendLookAndFeelChange();
    if (getParentComponent() == nullptr)
        sendLookAndFeelChange();
    for (const auto& window : workspace.windows()) // caption buttons differ in size
        window->resized();
    if (auto* top = getTopLevelComponent())
        top->resized();
    manager.commandStatusChanged();
}

Rectangle<int> MainComponent::centred(int w, int h) const {
    const auto area = workspace.getLocalBounds();
    const auto size = PanelWindow::outerSize(w, h);
    const int cascade = (int) (devices.size() + utilities.size()) % 6 * 22;
    return size.withPosition(juce::jmax(0, (area.getWidth() - size.getWidth()) / 2 + cascade - 40), juce::jmax(0, (area.getHeight() - size.getHeight()) / 3 + cascade));
}

void MainComponent::applyDefaultLayout() {
    const auto area = workspace.getLocalBounds();
    const int split = juce::jlimit(400, 560, juce::roundToInt(area.getWidth() * 0.37)), mixerHeight = juce::jlimit(230, 320, area.getHeight() * 2 / 5);
    const int upper = area.getHeight() - mixerHeight;
    const std::tuple<PanelType, Rectangle<int>, bool> positions[] = {
        { PanelType::channelRack, { 0, 0, split, upper }, true },
        { PanelType::playlist, { split, 0, area.getWidth() - split, upper }, true },
        { PanelType::mixer, { 0, upper, area.getWidth(), mixerHeight }, true },
        { PanelType::pianoRoll, area.withSizeKeepingCentre(area.getWidth() * 7 / 8, area.getHeight() * 7 / 8), false },
        { PanelType::vocals, area.withSizeKeepingCentre(juce::jmin(960, area.getWidth() * 7 / 8), juce::jmin(520, area.getHeight() * 7 / 8)), false },
    };
    for (const auto& [type, bounds, visible] : positions) {
        auto* window = panels.at(type);
        window->setSnap(PanelWindow::Snap::none);
        window->setFloatingBounds(bounds);
        window->setBounds(bounds);
        window->setVisible(visible);
        topBar.setPanelVisible(type, visible);
    }
    topBar.setPanelVisible(PanelType::browser, browserVisible);
}

static const std::pair<PanelType, const char*> layoutNames[] = {
    { PanelType::channelRack, "channelRack" }, { PanelType::pianoRoll, "pianoRoll" }, { PanelType::playlist, "playlist" }, { PanelType::mixer, "mixer" }, { PanelType::vocals, "vocals" },
};

void MainComponent::saveLayout() {
    if (! layoutReady || workspace.getWidth() == 0)
        return;
    auto& values = owner.preferences().values();
    const double w = workspace.getWidth(), h = workspace.getHeight();
    for (const auto& [type, name] : layoutNames) {
        const auto* window = panels.at(type);
        const auto b = window->restoredBounds();
        values.setValue(juce::String("layout.") + name, juce::StringArray { juce::String(b.getX() / w, 5), juce::String(b.getY() / h, 5), juce::String(b.getWidth() / w, 5),
                                                                            juce::String(b.getHeight() / h, 5), juce::String((int) window->snap()), juce::String((int) window->isVisible()) }.joinIntoString(" "));
    }
    values.setValue("browserWidth", browserWidth);
    values.setValue("browserVisible", browserVisible);
}

void MainComponent::restoreLayout() {
    applyDefaultLayout();
    const auto& values = owner.preferences().values();
    const double w = workspace.getWidth(), h = workspace.getHeight();
    for (const auto& [type, name] : layoutNames) {
        const auto parts = juce::StringArray::fromTokens(values.getValue(juce::String("layout.") + name), " ", "");
        if (parts.size() != 6)
            continue;
        auto* window = panels.at(type);
        auto b = Rectangle<double>(parts[0].getDoubleValue() * w, parts[1].getDoubleValue() * h, parts[2].getDoubleValue() * w, parts[3].getDoubleValue() * h).toNearestInt();
        b.setSize(juce::jlimit(260, juce::jmax(260, workspace.getWidth()), b.getWidth()), juce::jlimit(120, juce::jmax(120, workspace.getHeight()), b.getHeight()));
        b.setPosition(juce::jlimit(60 - b.getWidth(), workspace.getWidth() - 60, b.getX()), juce::jlimit(0, workspace.getHeight() - PanelWindow::titleHeight, b.getY()));
        window->setBounds(b);
        window->setFloatingBounds(b);
        if (const int snap = parts[4].getIntValue(); snap > 0 && snap <= (int) PanelWindow::Snap::maximised)
            window->setSnap((PanelWindow::Snap) snap);
        window->setVisible(parts[5].getIntValue() != 0);
        topBar.setPanelVisible(type, window->isVisible());
    }
    workspace.repaint();
}

PanelWindow* MainComponent::windowFor(PanelType type) const {
    const auto found = panels.find(type);
    return found != panels.end() ? found->second : nullptr;
}

void MainComponent::setPanelVisible(PanelType type, bool visible) {
    if (type == PanelType::browser) {
        browserVisible = visible;
        resized();
    } else {
        auto* window = panels.at(type);
        window->setVisible(visible);
        if (visible)
            window->toFront(true);
        workspace.repaint();
    }
    topBar.setPanelVisible(type, visible);
    saveLayout();
}

void MainComponent::showPanel(PanelType type) { setPanelVisible(type, true); }

void MainComponent::closeWindow(PanelWindow& window) {
    // Called from the window's own button, so it is deleted once that click is finished.
    std::erase_if(devices, [&](const auto& d) { return d.second == &window; });
    std::erase_if(utilities, [&](const auto& u) { return u.second == &window; });
    window.setVisible(false);
    workspace.repaint();
    juce::MessageManager::callAsync([safe = SafePointer(this), target = SafePointer(&window)] { if (safe && target) safe->workspace.remove(*target); });
}

void MainComponent::editDevice(Id device) {
    if (const auto found = devices.find(device); found != devices.end()) {
        found->second->toFront(true);
        return;
    }
    const auto* found = owner.project().findDevice(device);
    if (found == nullptr)
        return;
    if (found->isPlugin()) {
        showPluginWindow(*found);
        return;
    }
    auto editor = createDeviceEditor(*this, device);
    const auto size = editor->getLocalBounds();
    auto& window = workspace.add(std::move(editor), Icon::synth, false);
    window.setBounds(centred(size.getWidth(), size.getHeight()));
    window.onClose = [this, &window] { closeWindow(window); };
    devices[device] = &window;
    window.setVisible(true);
    window.toFront(true);
    workspace.repaint();
}

void MainComponent::showPluginWindow(const Device& device) {
    if (const auto open = pluginWindows.find(device.id); open != pluginWindows.end()) {
        open->second->toFront(true);
        return;
    }
    auto plugin = owner.plugins().find(device.id);
    if (plugin == nullptr) {
        owner.post(device.pluginName + " is not installed or did not load. Scan for plugins in the settings", true);
        return;
    }
    auto window = std::make_unique<PluginWindow>(device.pluginName, plugin, look.theme().skyUpper, *this);
    window->onClose = [this, id = device.id] {
        // Deleted once the click on its button is finished
        juce::MessageManager::callAsync([safe = SafePointer(this), id] { if (safe) safe->pluginWindows.erase(id); });
    };
    pluginWindows[device.id] = std::move(window);
}

void MainComponent::showUtility(const juce::String& name, Icon icon, std::function<std::unique_ptr<Panel>()> create, bool resizable) {
    if (const auto found = utilities.find(name); found != utilities.end())
        closeWindow(*found->second);
    auto panel = create();
    const auto size = panel->getLocalBounds();
    auto& window = workspace.add(std::move(panel), icon, resizable);
    window.setBounds(centred(size.getWidth(), size.getHeight()));
    window.onClose = [this, &window] { closeWindow(window); };
    utilities[name] = &window;
    window.setVisible(true);
    window.toFront(true);
    workspace.repaint();
}

// ---- Session events ----

void MainComponent::projectClosing() {
    for (auto& [device, window] : std::map(devices))
        closeWindow(*window);
    pluginWindows.clear();
}

void MainComponent::projectChanged(const Project&, const Project& now) {
    for (auto& [device, window] : std::map(devices))
        if (now.findDevice(device) == nullptr)
            closeWindow(*window);
    std::erase_if(pluginWindows, [&](const auto& w) { return ! w.second->shows(owner.plugins().find(w.first)); });
    updateTitles();
    manager.commandStatusChanged();
}

void MainComponent::updateTitles() {
    for (const auto& window : workspace.windows())
        window->setTitle(window->panel().panelTitle());
    if (onTitleChanged)
        onTitleChanged();
}

juce::String MainComponent::windowTitle() const { return (owner.hasUnsavedChanges() ? "*" : "") + owner.displayName() + " - Sonarium"; }

void MainComponent::messagePosted(const juce::String& text, bool isError) {
    setHint(text);
    hintUntil = juce::Time::getMillisecondCounter() + (isError ? 7000 : 3500);
}

void MainComponent::setHint(const juce::String& text) {
    topBar.setHint(text);
    hintUntil = juce::Time::getMillisecondCounter() + 1200;
}

void MainComponent::timerCallback() {
    keyStateChanged(false, nullptr); // another window may have taken the release of a key
    if (onTitleChanged)
        onTitleChanged();
    if (juce::Time::getMillisecondCounter() < hintUntil)
        return;
    juce::String text;
    auto* c = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    if (c == this || isParentOf(c))
        for (; c != nullptr && c != this && text.isEmpty(); c = c->getParentComponent())
            if (auto* client = dynamic_cast<juce::TooltipClient*>(c))
                text = client->getTooltip();
    if (text.isEmpty())
        text = owner.isLearningController() ? "Move a knob on your MIDI device" : owner.isRecording() ? "Recording..." : owner.isRecordArmed() ? "Ready to record: press Play" : owner.songMode() ? "Song mode" : "Pattern mode";
    topBar.setHint(text);
}

void MainComponent::changeListenerCallback(juce::ChangeBroadcaster* source) {
    auto& values = owner.preferences().values();
    if (source == manager.getKeyMappings()) {
        if (const auto xml = manager.getKeyMappings()->createXml(true))
            values.setValue("shortcuts", xml.get());
    } else if (const auto xml = owner.audio().devices().createStateXml()) { // null while the defaults are in use
        values.setValue("audioDevice", xml.get());
    }
}

void MainComponent::onFrame() {
    const auto now = juce::Time::getMillisecondCounter();
    if (now - lastFrame < 14) // at most about 60 frames a second on faster displays
        return;
    lastFrame = now;
    // A dialog that a shortcut opened gets the release of its key
    if (heldKey.isValid() && ! juce::KeyPress::isKeyCurrentlyDown(heldKey.getKeyCode()))
        heldKey = {};
    topBar.frame();
    if (browserVisible)
        browser.frame();
    for (const auto& window : workspace.windows())
        if (window->isVisible())
            window->panel().frame();
}

std::vector<Shell::PluginChoice> MainComponent::plugins(bool instruments) {
    std::vector<PluginChoice> result;
    for (const auto& d : owner.plugins().installed())
        if (d.isInstrument == instruments)
            result.push_back({ d.createIdentifierString(), d.name });
    return result;
}

void MainComponent::automate(Id target, const juce::String& param) {
    auto& store = owner.projectStore();
    auto args = makeArgs({ { "target", target }, { "param", param } });
    if (const auto plugin = param.startsWith(pluginParamPrefix) ? owner.plugins().find(target) : nullptr)
        for (const auto& p : plugin->automatableParameters())
            if (p.id == param) { // the project does not know plugin parameters, so describe it here
                const auto name = owner.project().describeTarget(target, p.name);
                const auto point = [&](int tick) { return makeArgs({ { "tick", tick }, { "value", juce::jlimit(0.0f, 1.0f, plugin->parameterValue(p.index)) } }); };
                args.getDynamicObject()->setProperty("name", name);
                args.getDynamicObject()->setProperty("points", juce::Array<juce::var> { point(0), point(owner.project().ticksPerBar() * 4) });
            }
    store.beginTransaction("Create automation clip");
    const auto created = owner.run("automation.add", args);
    if (! created.ok()) {
        store.rollbackTransaction();
        return;
    }
    const int length = juce::jmax(owner.project().songLength(), owner.project().ticksPerBar() * 4);
    const auto track = owner.freeTrack(0, length);
    juce::Array<juce::var> clips { makeArgs({ { "kind", "automation" }, { "source", created.id() }, { "track", track }, { "start", 0 }, { "length", length } }) };
    owner.run("clips.add", makeArgs({ { "clips", clips } }));
    store.commitTransaction();
    showPanel(PanelType::playlist);
    owner.setSongMode(true);
    owner.post("Automation clip created. Click its line in the playlist to add points");
}

// ---- Files ----

void MainComponent::chooseFile(const juce::String& title, const File& start, const juce::String& pattern, bool save, std::function<void(File)> done) {
    chooser = std::make_unique<juce::FileChooser>(title, start, pattern);
    using B = juce::FileBrowserComponent;
    chooser->launchAsync(save ? B::saveMode | B::canSelectFiles | B::warnAboutOverwriting : B::openMode | B::canSelectFiles, [done](const juce::FileChooser& c) {
        if (c.getResult() != File())
            done(c.getResult());
    });
}

static File projectFolder(Session& s) {
    if (s.file() != File())
        return s.file().getParentDirectory();
    const File last(s.preferences().values().getValue("projectFolder"));
    return last.isDirectory() ? last : File::getSpecialLocation(File::userDocumentsDirectory);
}

void MainComponent::writeProject(const File& file, bool withSamples, const std::function<void()>& then) {
    const auto result = owner.save(file, withSamples);
    if (result.failed()) {
        juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(juce::MessageBoxIconType::WarningIcon, "The project was not saved", result.getErrorMessage(), "OK", this), nullptr);
        return;
    }
    owner.preferences().values().setValue("projectFolder", file.getParentDirectory().getFullPathName());
    owner.post("Saved " + file.getFileName());
    if (then)
        then();
}

void MainComponent::saveProject(bool as, bool withSamples, std::function<void()> then) {
    if (! as && owner.file() != File()) {
        writeProject(owner.file(), withSamples, then);
        return;
    }
    const auto suggested = projectFolder(owner).getChildFile(File::createLegalFileName(owner.displayName()) + ProjectFile::extension);
    chooseFile(withSamples ? "Save the project with its samples" : "Save the project", suggested, "*" + ProjectFile::extension, true, [this, withSamples, then](const File& f) {
        writeProject(withExtension(f, ProjectFile::extension), withSamples, then);
    });
}

void MainComponent::confirmDiscard(std::function<void()> proceed) {
    if (owner.isRecording())
        owner.stop(); // the take becomes part of the project, and is asked about
    if (! owner.hasUnsavedChanges()) {
        proceed();
        return;
    }
    const auto options = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon).withTitle("Save changes to \"" + owner.displayName() + "\"?")
                             .withMessage("Your changes will be lost if you do not save them.").withButton("Save", 1).withButton("Don't save", 2).withButton("Cancel", 0).withAssociatedComponent(this);
    juce::AlertWindow::showAsync(options, [safe = SafePointer(this), proceed](int choice) {
        if (safe == nullptr || choice == 0)
            return;
        if (choice == 1)
            safe->saveProject(false, false, proceed);
        else
            proceed();
    });
}

void MainComponent::replaceProject(std::function<juce::Result()> load) {
    confirmDiscard([this, load] {
        const auto result = load();
        if (result.failed())
            juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(juce::MessageBoxIconType::WarningIcon, "The project could not be opened", result.getErrorMessage(), "OK", this), nullptr);
        else
            browser.refresh();
    });
}

void MainComponent::openProjectFile(const File& file) {
    replaceProject([this, file] { return file == File() ? owner.openDemo() : owner.open(file); }); // the browser lists the demo without a file
}

juce::PopupMenu MainComponent::templateMenu() {
    juce::PopupMenu menu, remove;
    for (const auto& t : Templates::list()) {
        if (t.file != File() && remove.getNumItems() == 0)
            menu.addSeparator();
        menu.addItem(t.name, [this, t] { replaceProject([this, t] { return owner.newFromTemplate(t); }); });
        if (t.file != File())
            remove.addItem(t.name, [file = t.file] { file.moveToTrash(); });
    }
    menu.addSeparator();
    menu.addCommandItem(&manager, app::saveTemplate);
    if (remove.getNumItems() > 0)
        menu.addSubMenu("Delete template", remove);
    return menu;
}

void MainComponent::offerRecovery() {
    const auto found = owner.findRecovery();
    if (! found)
        return;
    const auto options = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon).withTitle("Restore unsaved work?")
                             .withMessage("Sonarium did not close normally. A copy of \"" + found->project.title + "\" from " + found->savedAt.toString(true, true, false) + " can be restored.")
                             .withButton("Restore", 1).withButton("Discard", 2).withButton("Later", 0).withAssociatedComponent(this);
    juce::AlertWindow::showAsync(options, [safe = SafePointer(this), recovery = *found](int choice) {
        if (safe && choice == 1)
            safe->owner.restore(recovery);
        else if (safe && choice == 2)
            safe->owner.discardRecovery();
    });
}

bool MainComponent::isInterestedInFileDrag(const juce::StringArray&) { return true; }

void MainComponent::filesDropped(const juce::StringArray& files, int, int) {
    for (const auto& path : files) {
        const File file(path);
        if (file.hasFileExtension(ProjectFile::extension)) {
            openProjectFile(file);
            return;
        }
        if (file.hasFileExtension(".mid;.midi")) {
            if (const auto result = owner.importMidi(file); result.failed())
                owner.post(result.getErrorMessage(), true);
        } else if (owner.samples().canRead(file)) {
            owner.addSampleChannel(file.getFullPathName());
        } else {
            owner.post(file.getFileName() + " is not a supported file", true);
        }
    }
}

// ---- Menus and commands ----

namespace {
struct CommandSpec {
    int id;
    const char* name;
    const char* description;
    const char* category;
    Icon icon;
    std::vector<juce::KeyPress> keys;
};
const std::vector<CommandSpec>& commandSpecs() {
    using K = juce::KeyPress;
    const int ctrl = juce::ModifierKeys::ctrlModifier, shift = juce::ModifierKeys::shiftModifier, alt = juce::ModifierKeys::altModifier;
    static const std::vector<CommandSpec> specs {
        { app::newProject, "New project", "Start with a drum kit and a synth", "File", Icon::newFile, { K('n', ctrl, 0) } },
        { app::newEmptyProject, "New empty project", "Start without channels", "File", Icon::count, { K('n', ctrl | shift, 0) } },
        { app::openProject, "Open...", "Open a project", "File", Icon::open, { K('o', ctrl, 0) } },
        { app::save, "Save", "Save the project", "File", Icon::save, { K('s', ctrl, 0) } },
        { app::saveAs, "Save as...", "Save the project under another name", "File", Icon::count, { K('s', ctrl | shift, 0) } },
        { app::saveWithSamples, "Save with samples...", "Copy all samples next to the project, to move or share it", "File", Icon::folder, {} },
        { app::saveTemplate, "Save as template...", "Keep this project to start new ones from", "File", Icon::count, {} },
        { app::openDemo, "Open demo song", "Open the demo song", "File", Icon::projectFile, {} },
        { app::importMidi, "Import MIDI file...", "Add the tracks of a MIDI file as channels", "File", Icon::midiFile, {} },
        { app::exportMidi, "Export song as MIDI...", "Write the arrangement as a MIDI file", "File", Icon::count, {} },
        { app::exportAudio, "Export audio...", "Render the song or pattern to a file", "File", Icon::exportAudio, { K('r', ctrl, 0) } },
        { app::quit, "Exit", "Close Sonarium", "File", Icon::count, {} },
        { app::undo, "Undo", "Undo the last change", "Edit", Icon::undo, { K('z', ctrl, 0) } },
        { app::redo, "Redo", "Repeat the change that was undone", "Edit", Icon::redo, { K('y', ctrl, 0), K('z', ctrl | shift, 0) } },
        { app::cut, "Cut", "Cut the selection", "Edit", Icon::slice, { K('x', ctrl, 0) } },
        { app::copy, "Copy", "Copy the selection", "Edit", Icon::count, { K('c', ctrl, 0) } },
        { app::paste, "Paste", "Paste after the selection, or at the playhead", "Edit", Icon::count, { K('v', ctrl, 0) } },
        { app::duplicate, "Duplicate", "Repeat the selection right after itself", "Edit", Icon::count, { K('b', ctrl, 0) } },
        { app::remove, "Delete", "Delete the selection", "Edit", Icon::erase, { K(K::deleteKey) } },
        { app::selectAll, "Select all", "Select everything in the front window", "Edit", Icon::select, { K('a', ctrl, 0) } },
        { app::quantize, "Quantize", "Move the selected notes to the grid", "Edit", Icon::magnet, { K('q', ctrl, 0) } },
        { app::playPause, "Play or pause", "Start or stop at the current position", "Transport", Icon::play, { K(K::spaceKey) } },
        { app::stop, "Stop", "Stop; again to return to the start", "Transport", Icon::stop, { K(K::spaceKey, ctrl, 0) } },
        { app::record, "Record", "Arm or disarm recording", "Transport", Icon::record, { K('r') } },
        { app::toggleMode, "Pattern or song mode", "Switch what is played", "Transport", Icon::song, { K('l') } },
        { app::metronome, "Metronome", "Click on every beat", "Transport", Icon::metronome, { K('m', ctrl, 0) } },
        { app::rewind, "Go to start", "Move the playhead to the start", "Transport", Icon::count, { K(K::homeKey) } },
        { app::loop, "Loop region", "Repeat the marked region in song mode", "Transport", Icon::loop, {} },
        { app::followPlayback, "Follow playback", "Scroll with the playhead", "Transport", Icon::count, {} },
        { app::typingKeyboard, "Typing keyboard to notes", "Play the selected channel with the computer keyboard", "Transport", Icon::keyboard, { K('t', ctrl, 0) } },
        { app::panic, "Silence all sound", "Stop every note and effect tail", "Transport", Icon::mute, { K('h', ctrl, 0) } },
        { app::recordNotes, "Record notes", "Record MIDI and typing keyboard into the pattern", "Transport", Icon::count, {} },
        { app::recordAudio, "Record audio", "Record the microphone or line input into the playlist", "Transport", Icon::microphone, {} },
        { app::recordControls, "Record knob movements", "Write what you do with knobs, faders and the pitch wheel during the song into automation clips", "Transport", Icon::count, {} },
        { app::countIn, "Count in before recording", "Click for one bar before a recording starts", "Transport", Icon::count, {} },
        { app::nextMarker, "Next marker", "Move the playhead to the next marker", "Transport", Icon::count, { K(K::pageDownKey) } },
        { app::previousMarker, "Previous marker", "Move the playhead to the marker before", "Transport", Icon::count, { K(K::pageUpKey) } },
        { app::addSampler, "Sample channel...", "Load an audio file as a channel", "Add", Icon::drum, {} },
        { app::addSynth, "Aqua Synth channel", "Add a synthesizer", "Add", Icon::synth, {} },
        { app::addPattern, "Pattern", "Add an empty pattern", "Add", Icon::pattern, { K(K::F4Key) } },
        { app::addTrack, "Playlist track", "Add a track to the playlist", "Add", Icon::playlist, {} },
        { app::addMixerTrack, "Mixer track", "Add an insert to the mixer", "Add", Icon::mixer, {} },
        { app::addAutomation, "Tempo automation", "Add an automation clip for the tempo", "Add", Icon::count, {} },
        { app::addVocals, "Vocal track", "Add a voice that sings or raps your lyrics", "Add", Icon::microphone, {} },
        { app::duplicatePattern, "Duplicate pattern", "Copy the current pattern", "Patterns", Icon::count, { K(K::F4Key, shift, 0) } },
        { app::nextPattern, "Next pattern", "Select the next pattern", "Patterns", Icon::count, { K(K::numberPadAdd) } },
        { app::previousPattern, "Previous pattern", "Select the previous pattern", "Patterns", Icon::count, { K(K::numberPadSubtract) } },
        { app::removePattern, "Delete pattern", "Delete the current pattern and its clips", "Patterns", Icon::erase, {} },
        { app::showPlaylist, "Playlist", "Show or hide the playlist", "View", Icon::playlist, { K(K::F5Key) } },
        { app::showChannelRack, "Channel rack", "Show or hide the channel rack", "View", Icon::channelRack, { K(K::F6Key) } },
        { app::showPianoRoll, "Piano roll", "Show or hide the piano roll", "View", Icon::pianoRoll, { K(K::F7Key) } },
        { app::showBrowser, "Browser", "Show or hide the browser", "View", Icon::browser, { K(K::F8Key) } },
        { app::showMixer, "Mixer", "Show or hide the mixer", "View", Icon::mixer, { K(K::F9Key) } },
        { app::showVocals, "Vocals", "Show or hide the vocals", "View", Icon::microphone, { K(K::F3Key) } },
        { app::closePanel, "Close front window", "Close the window in front", "View", Icon::count, { K('w', ctrl, 0), K(K::escapeKey) } },
        { app::aeroMode, "Windows 7 Aero mode", "Windows 7 styling for the whole interface", "View", Icon::bubble, {} },
        { app::darkMode, "Dark theme", "Deep ocean colours", "View", Icon::moon, { K('d', ctrl | alt, 0) } },
        { app::blackMode, "Black theme", "Flat, modern look in black and grey instead of glass", "View", Icon::count, {} },
        { app::resetLayout, "Reset window layout", "Arrange the windows as on the first start", "View", Icon::count, { K(K::F5Key, ctrl, 0) } },
        { app::fullScreen, "Full screen", "Use the whole display", "View", Icon::count, { K(K::F11Key) } },
        { app::settings, "Settings...", "Appearance, audio, MIDI, folders and shortcuts", "Options", Icon::settings, { K(K::F10Key) } },
        { app::sampleFolders, "Sample folders...", "Choose folders shown in the browser", "Options", Icon::folder, {} },
        { app::scanPlugins, "VST3 plugins...", "Find installed instruments and effects", "Options", Icon::plugin, {} },
        { app::vocalSettings, "Vocal engines...", "See what is installed, and choose the processor and quality", "Options", Icon::microphone, {} },
        { app::guide, "Guide", "How to make a song, and all mouse gestures", "Help", Icon::note, {} },
        { app::shortcuts, "Keyboard shortcuts...", "See and change the shortcuts", "Help", Icon::keyboard, { K(K::F1Key) } },
        { app::about, "About Sonarium", "Version and licences", "Help", Icon::bubble, {} },
    };
    return specs;
}
const CommandSpec* specFor(int id) {
    for (const auto& s : commandSpecs())
        if (s.id == id)
            return &s;
    return nullptr;
}
std::optional<EditAction> editActionFor(int id) {
    switch (id) {
        case app::cut: return EditAction::cut;
        case app::copy: return EditAction::copy;
        case app::paste: return EditAction::paste;
        case app::duplicate: return EditAction::duplicate;
        case app::remove: return EditAction::remove;
        case app::selectAll: return EditAction::selectAll;
        case app::quantize: return EditAction::quantize;
        default: return {};
    }
}
} // namespace

void MainComponent::getAllCommands(juce::Array<juce::CommandID>& ids) {
    for (const auto& s : commandSpecs())
        ids.add(s.id);
}

void MainComponent::getCommandInfo(juce::CommandID id, juce::ApplicationCommandInfo& info) {
    const auto* s = specFor(id);
    if (s == nullptr)
        return;
    info.setInfo(s->name, s->description, s->category, 0);
    for (const auto& key : s->keys)
        info.defaultKeypresses.add(key);
    const auto& p = owner.project();
    const auto visible = [this](PanelType t) { const auto it = panels.find(t); return it != panels.end() && it->second->isVisible(); };
    switch (id) {
        case app::undo: info.setActive(owner.projectStore().undoLabel().isNotEmpty()); break;
        case app::redo: info.setActive(owner.projectStore().redoLabel().isNotEmpty()); break;
        case app::removePattern: info.setActive(p.patterns.size() > 1); break;
        case app::record: info.setTicked(owner.isRecordArmed()); break;
        case app::metronome: info.setTicked(owner.metronome()); break;
        case app::loop: info.setTicked(p.loopEnabled); break;
        case app::toggleMode: info.setTicked(owner.songMode()); break;
        case app::followPlayback: info.setTicked(owner.preferences().values().getBoolValue("followPlayback", true)); break;
        case app::countIn: info.setTicked(owner.preferences().values().getBoolValue("countIn", false)); break;
        case app::nextMarker:
        case app::previousMarker: info.setActive(! p.markers.empty()); break;
        case app::typingKeyboard: info.setTicked(owner.preferences().values().getBoolValue("typingKeyboard", false)); break;
        case app::recordNotes: info.setTicked(owner.recordSource() == Session::RecordSource::notes); break;
        case app::recordAudio: info.setTicked(owner.recordSource() == Session::RecordSource::audio); break;
        case app::recordControls: info.setTicked(owner.recordSource() == Session::RecordSource::controls); break;
        case app::showPlaylist: info.setTicked(visible(PanelType::playlist)); break;
        case app::showChannelRack: info.setTicked(visible(PanelType::channelRack)); break;
        case app::showPianoRoll: info.setTicked(visible(PanelType::pianoRoll)); break;
        case app::showMixer: info.setTicked(visible(PanelType::mixer)); break;
        case app::showVocals: info.setTicked(visible(PanelType::vocals)); break;
        case app::showBrowser: info.setTicked(browserVisible); break;
        case app::aeroMode: info.setTicked(look.theme().aero); break;
        case app::darkMode:
            info.setTicked(look.theme().dark);
            info.setActive(! look.theme().black); // always dark
            break;
        case app::blackMode: info.setTicked(look.theme().black); break;
        default: break;
    }
    if (const auto action = editActionFor(id)) {
        const auto* front = workspace.front();
        info.setActive(front != nullptr && front->isVisible() && front->panel().canEdit(*action));
    }
}

juce::PopupMenu MainComponent::getMenuForIndex(int index, const juce::String&) {
    juce::PopupMenu menu;
    const auto add = [&](std::initializer_list<int> ids) {
        for (int id : ids) {
            if (id == 0) {
                menu.addSeparator();
                continue;
            }
            const auto* s = specFor(id);
            menu.addCommandItem(&manager, id, s->name, s->icon != Icon::count ? icons::create(s->icon, look.theme()) : nullptr);
        }
    };
    switch (index) {
        case 0: {
            add({ app::newProject, app::newEmptyProject });
            menu.addSubMenu("New from template", templateMenu());
            add({ app::openProject });
            juce::PopupMenu recent;
            for (const auto& path : owner.preferences().recentFiles())
                recent.addItem(File(path).getFileName(), File(path).existsAsFile(), false, [this, path] { openProjectFile(File(path)); });
            menu.addSubMenu("Open recent", recent, recent.getNumItems() > 0);
            add({ app::openDemo, 0, app::save, app::saveAs, app::saveWithSamples, 0, app::importMidi, app::exportMidi, app::exportAudio, 0, app::quit });
            break;
        }
        case 1:
            add({ app::undo, app::redo });
            menu.addSubMenu("History", historyMenu(owner), owner.projectStore().undoLabel().isNotEmpty() || owner.projectStore().redoLabel().isNotEmpty());
            add({ 0, app::cut, app::copy, app::paste, app::duplicate, app::remove, app::selectAll, 0, app::quantize });
            break;
        case 2: {
            add({ app::addSampler, app::addSynth });
            juce::PopupMenu hosted;
            for (const auto& p : plugins(true))
                hosted.addItem(p.name, [this, p] { browser.activate({ DragItem::Type::instrument, p.id, 0, p.name }); });
            if (hosted.getNumItems() > 0)
                menu.addSubMenu("Plugin channel", hosted, true, icons::create(Icon::plugin, look.theme()));
            add({ 0, app::addPattern, app::duplicatePattern, app::removePattern, 0, app::addTrack, app::addMixerTrack, app::addVocals, app::addAutomation });
            break;
        }
        case 3: {
            add({ app::showPlaylist, app::showChannelRack, app::showPianoRoll, app::showBrowser, app::showMixer, app::showVocals, 0, app::closePanel, app::resetLayout, app::fullScreen, 0, app::aeroMode, app::darkMode, app::blackMode });
            juce::PopupMenu accents;
            const std::pair<const char*, int> hues[] = { { "Sky", 200 }, { "Lagoon", 182 }, { "Ocean", 215 }, { "Leaf", 140 }, { "Twilight", 260 }, { "Coral", 12 } };
            for (const auto& [name, hue] : hues)
                accents.addItem(name, true, owner.preferences().accentHue() == hue, [this, h = hue] { owner.preferences().setAccentHue(h); applyTheme(); });
            menu.addSubMenu("Accent colour", accents);
            break;
        }
        case 4:
            add({ app::playPause, app::stop, app::rewind, app::record, app::recordNotes, app::recordAudio, app::recordControls, app::countIn, 0, app::previousMarker, app::nextMarker, 0, app::toggleMode, app::metronome, app::loop, app::followPlayback, app::typingKeyboard, app::panic, 0, app::sampleFolders, app::scanPlugins, app::vocalSettings, app::settings });
            break;
        default: add({ app::guide, app::shortcuts, 0, app::about }); break;
    }
    return menu;
}

bool MainComponent::perform(const InvocationInfo& info) {
    auto& prefs = owner.preferences();
    const auto toggle = [&](PanelType t) {
        auto* window = panels.at(t);
        // A window hidden behind others comes forward first
        const bool covered = window->isVisible() && workspace.front() != window && std::any_of(workspace.windows().begin(), workspace.windows().end(), [&](const auto& w) {
            return w.get() != window && w->isVisible() && w->getBounds().intersects(window->getBounds()) && workspace.getIndexOfChildComponent(w.get()) > workspace.getIndexOfChildComponent(window);
        });
        setPanelVisible(t, covered || ! window->isVisible());
    };
    const auto flip = [&](const char* key, bool fallback) { prefs.values().setValue(key, ! prefs.values().getBoolValue(key, fallback)); };
    const auto selectPatternAt = [&](int direction) {
        const auto& patterns = owner.project().patterns;
        for (size_t i = 0; i < patterns.size(); ++i)
            if (patterns[i].id == owner.currentPattern()) {
                owner.selectPattern(patterns[(size_t) juce::jlimit(0, (int) patterns.size() - 1, (int) i + direction)].id);
                break;
            }
    };
    if (const auto action = editActionFor(info.commandID)) {
        if (auto* front = workspace.front(); front != nullptr && front->isVisible())
            front->panel().edit(*action);
        return true;
    }
    switch (info.commandID) {
        case app::newProject: confirmDiscard([this] { owner.newProject(false); }); break;
        case app::newEmptyProject: confirmDiscard([this] { owner.newProject(true); }); break;
        case app::openProject:
            chooseFile("Open a project", projectFolder(owner), "*" + ProjectFile::extension, false, [this](const File& f) { openProjectFile(f); });
            break;
        case app::openDemo: replaceProject([this] { return owner.openDemo(); }); break;
        case app::saveTemplate:
            askForText(topBar, "Template name", owner.project().title, [this](const juce::String& name) {
                const auto result = owner.saveTemplate(name);
                owner.post(result.failed() ? result.getErrorMessage() : "Saved. It is in File > New from template", result.failed());
            });
            break;
        case app::save: saveProject(false, false); break;
        case app::saveAs: saveProject(true, false); break;
        case app::saveWithSamples: saveProject(true, true); break;
        case app::importMidi:
            chooseFile("Import a MIDI file", projectFolder(owner), "*.mid;*.midi", false, [this](const File& f) {
                if (const auto result = owner.importMidi(f); result.failed())
                    owner.post(result.getErrorMessage(), true);
            });
            break;
        case app::exportMidi:
            chooseFile("Export the song as MIDI", projectFolder(owner).getChildFile(File::createLegalFileName(owner.displayName()) + ".mid"), "*.mid", true, [this](const File& f) {
                const auto target = withExtension(f, ".mid");
                const auto result = MidiFiles::writeSong(owner.project(), target);
                owner.post(result.failed() ? result.getErrorMessage() : "Wrote " + target.getFileName(), result.failed());
            });
            break;
        case app::exportAudio: showUtility("Export", Icon::exportAudio, [this] { return createExport(*this); }); break;
        case app::quit: if (onQuit) onQuit(); break;
        case app::undo: owner.undo(); break;
        case app::redo: owner.redo(); break;

        case app::playPause: owner.togglePlay(); break;
        case app::stop: owner.stop(); break;
        case app::record: owner.setRecordArmed(! owner.isRecordArmed()); break;
        case app::recordNotes: owner.setRecordSource(Session::RecordSource::notes); break;
        case app::recordAudio: owner.setRecordSource(Session::RecordSource::audio); break;
        case app::recordControls: owner.setRecordSource(Session::RecordSource::controls); break;
        case app::toggleMode: owner.setSongMode(! owner.songMode()); break;
        case app::countIn: prefs.values().setValue("countIn", ! prefs.values().getBoolValue("countIn", false)); break;
        case app::nextMarker:
        case app::previousMarker: {
            const auto& markers = owner.project().markers;
            const double now = owner.position();
            const Marker* target = nullptr;
            for (const auto& m : markers)
                if (info.commandID == app::nextMarker ? target == nullptr && m.tick > now + 1.0 : m.tick < now - ticksPerBeat * (owner.isPlaying() ? 1.0 : 0.001))
                    target = &m;
            if (target != nullptr) {
                owner.setSongMode(true);
                owner.seek(target->tick);
            }
            break;
        }
        case app::metronome: owner.setMetronome(! owner.metronome()); break;
        case app::rewind: owner.seek(0); break;
        case app::loop: {
            const auto& p = owner.project();
            const bool on = ! p.loopEnabled;
            if (on && p.loopEnd <= p.loopStart) // nothing marked yet: the whole song
                owner.run("project.set", makeArgs({ { "loopEnabled", true }, { "loopStart", 0 }, { "loopEnd", juce::jmax(p.songLength(), p.ticksPerBar()) } }));
            else
                owner.run("project.set", makeArgs({ { "loopEnabled", on } }));
            break;
        }
        case app::followPlayback: flip("followPlayback", true); break;
        case app::typingKeyboard:
            releaseTypedKeys();
            flip("typingKeyboard", false);
            owner.post(prefs.values().getBoolValue("typingKeyboard") ? "Typing keyboard on: Z to M and Q to U play notes" : "Typing keyboard off");
            break;
        case app::panic: owner.silence(); break;

        case app::addSampler:
            chooseFile("Load a sound", File::getSpecialLocation(File::userMusicDirectory), owner.samples().supportedWildcard(), false, [this](const File& f) { owner.addSampleChannel(f.getFullPathName()); });
            break;
        case app::addSynth: browser.activate({ DragItem::Type::instrument, "synth" }); break;
        case app::addPattern:
            if (const auto result = owner.run("pattern.add", makeArgs({})); result.ok())
                owner.selectPattern(result.id());
            break;
        case app::duplicatePattern:
            if (const auto result = owner.run("pattern.duplicate", makeArgs({ { "pattern", owner.currentPattern() } })); result.ok())
                owner.selectPattern(result.id());
            break;
        case app::removePattern: owner.run("pattern.remove", makeArgs({ { "pattern", owner.currentPattern() } })); break;
        case app::nextPattern: selectPatternAt(1); break;
        case app::previousPattern: selectPatternAt(-1); break;
        case app::addTrack: owner.run("track.add", makeArgs({})); showPanel(PanelType::playlist); break;
        case app::addMixerTrack:
            if (const auto result = owner.run("mixer.add", makeArgs({})); result.ok())
                owner.selectMixerTrack(result.id());
            showPanel(PanelType::mixer);
            break;
        case app::addAutomation: automate(0, "bpm"); break;
        case app::addVocals: owner.run("vocal.addTrack", makeArgs({})); showPanel(PanelType::vocals); break;

        case app::showPlaylist: toggle(PanelType::playlist); break;
        case app::showChannelRack: toggle(PanelType::channelRack); break;
        case app::showPianoRoll: toggle(PanelType::pianoRoll); break;
        case app::showMixer: toggle(PanelType::mixer); break;
        case app::showVocals: toggle(PanelType::vocals); break;
        case app::showBrowser: setPanelVisible(PanelType::browser, ! browserVisible); break;
        case app::closePanel:
            if (auto* front = workspace.front(); front != nullptr && front->isVisible() && front->onClose)
                front->onClose();
            break;
        case app::aeroMode: // from the black look this goes back to Aero
            prefs.setAero(prefs.black() || ! prefs.aero());
            prefs.setBlack(false);
            applyTheme();
            break;
        case app::darkMode: prefs.setDark(! prefs.dark()); applyTheme(); break;
        case app::blackMode: prefs.setBlack(! prefs.black()); applyTheme(); break;
        case app::resetLayout: applyDefaultLayout(); saveLayout(); workspace.repaint(); break;
        case app::fullScreen:
            if (auto* window = findParentComponentOfClass<juce::ResizableWindow>()) {
                auto& desktop = juce::Desktop::getInstance();
                desktop.setKioskModeComponent(desktop.getKioskModeComponent() == nullptr ? window : nullptr, false);
            }
            break;
        case app::settings: showUtility("Settings", Icon::settings, [this] { return createSettings(*this, SettingsPage::appearance); }); break;
        case app::sampleFolders: showUtility("Settings", Icon::settings, [this] { return createSettings(*this, SettingsPage::folders); }); break;
        case app::scanPlugins: showUtility("Settings", Icon::settings, [this] { return createSettings(*this, SettingsPage::plugins); }); break;
        case app::vocalSettings: showUtility("Settings", Icon::settings, [this] { return createSettings(*this, SettingsPage::vocals); }); break;
        case app::shortcuts: showUtility("Settings", Icon::settings, [this] { return createSettings(*this, SettingsPage::shortcuts); }); break;
        case app::guide: showUtility("Guide", Icon::note, [this] { return createGuide(*this); }, true); break;
        case app::about: showUtility("About", Icon::bubble, [this] { return createAbout(*this); }); break;
        default: return false;
    }
    manager.commandStatusChanged();
    return true;
}

// ---- Typing keyboard ----

/** Commands that go on while their key is held. */
static bool repeats(int command) {
    switch (command) {
        case app::undo:
        case app::redo:
        case app::nextPattern:
        case app::previousPattern:
        case app::nextMarker:
        case app::previousMarker: return true;
        default: return false;
    }
}

bool MainComponent::keyPressed(const juce::KeyPress& key, juce::Component*) {
    const bool held = key == std::exchange(heldKey, key);
    if (const int command = held ? manager.getKeyMappings()->findCommandForKeyPress(key) : 0; command != 0 && ! repeats(command))
        return true;
    if (! owner.preferences().values().getBoolValue("typingKeyboard", false) || key.getModifiers().isAnyModifierKeyDown())
        return false;
    // Two rows as on a tracker or FL Studio: Z = C5, Q = C6
    static const juce::String lower = "ZSXDCVGBHNJM,L.;/", upper = "Q2W3ER5T6Y7UI9O0P";
    const auto character = juce::CharacterFunctions::toUpperCase((juce::juce_wchar) key.getKeyCode());
    int note = -1;
    if (const int i = lower.indexOfChar(character); i >= 0)
        note = 60 + i;
    else if (const int j = upper.indexOfChar(character); j >= 0)
        note = 72 + j;
    if (note < 0)
        return false;
    if (typedKeys.emplace(key.getKeyCode(), TypedKey { owner.currentChannel(), note }).second)
        owner.playNote(owner.currentChannel(), note, 0.8f, true);
    return true;
}

bool MainComponent::keyStateChanged(bool isKeyDown, juce::Component* source) {
    if (! isKeyDown && (source != nullptr || ! juce::KeyPress::isKeyCurrentlyDown(heldKey.getKeyCode())))
        heldKey = {};
    for (auto it = typedKeys.begin(); it != typedKeys.end();) {
        if (! juce::KeyPress::isKeyCurrentlyDown(it->first) || ! juce::Process::isForegroundProcess()) {
            owner.playNote(it->second.channel, it->second.note, 0.0f, false);
            it = typedKeys.erase(it);
        } else {
            ++it;
        }
    }
    return false;
}

void MainComponent::releaseTypedKeys() {
    for (const auto& [code, typed] : typedKeys)
        owner.playNote(typed.channel, typed.note, 0.0f, false);
    typedKeys.clear();
}

} // namespace sonarium
