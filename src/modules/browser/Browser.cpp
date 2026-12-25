#include "modules/browser/Browser.h"

#include "project/FactoryContent.h"
#include "project/ProjectFile.h"

namespace sonarium {

using juce::File;
using juce::Rectangle;

void drawWaveform(juce::Graphics& g, Rectangle<float> r, const SampleData& data, double from, double to, juce::Colour colour) {
    if (data.peaks.empty() || r.isEmpty())
        return;
    const auto clip = g.getClipBounds().toFloat().getIntersection(r);
    const double count = (double) data.length() / SampleData::peakBlock;
    juce::RectangleList<float> bars;
    const float middle = r.getCentreY(), half = r.getHeight() * 0.48f;
    for (float x = std::floor(clip.getX()); x < clip.getRight(); x += 1.0f) {
        const double a = (from + (to - from) * (x - r.getX()) / r.getWidth()) * count, b = (from + (to - from) * (x + 1.0f - r.getX()) / r.getWidth()) * count;
        const int first = juce::jmax(0, (int) a), last = juce::jmin((int) data.peaks.size() - 1, juce::jmax(first, (int) std::ceil(b) - 1));
        if (first > last)
            continue;
        auto range = data.peaks[(size_t) first];
        for (int i = first + 1; i <= last; ++i)
            range = range.getUnionWith(data.peaks[(size_t) i]);
        const float top = middle - juce::jlimit(-1.0f, 1.0f, range.getEnd()) * half, bottom = middle - juce::jlimit(-1.0f, 1.0f, range.getStart()) * half;
        bars.addWithoutMerging({ x, top, 1.0f, juce::jmax(1.0f, bottom - top) });
    }
    g.setColour(colour);
    g.fillRectList(bars);
}

// ---- Tree rows ----

struct Browser::Node : juce::TreeViewItem {
    enum class Kind { group, folder, item };

    Node(Browser& b, Kind k, const juce::String& t, Icon i) : browser(b), kind(k), title(t), icon(i) {}

    static std::unique_ptr<Node> forFile(Browser& b, const File& f) {
        auto node = std::make_unique<Node>(b, f.isDirectory() ? Kind::folder : Kind::item, f.isDirectory() ? f.getFileName() : f.getFileNameWithoutExtension(), Icon::audioFile);
        node->file = f;
        if (f.isDirectory())
            node->icon = Icon::folder;
        else if (f.hasFileExtension(ProjectFile::extension)) {
            node->icon = Icon::projectFile;
            node->item = DragItem { DragItem::Type::project, f.getFullPathName() };
        } else if (f.hasFileExtension(".mid;.midi")) {
            node->icon = Icon::midiFile;
            node->item = DragItem { DragItem::Type::midi, f.getFullPathName() };
        } else
            node->item = DragItem { DragItem::Type::sample, FactoryContent::pathFor(f) };
        return node;
    }

    bool mightContainSubItems() override { return kind != Kind::item; }
    juce::String getUniqueName() const override { return title.replaceCharacter('/', '_') + (kind == Kind::group ? "#" : ""); }
    int getItemHeight() const override { return kind == Kind::group ? 23 : 20; }
    bool canBeSelected() const override { return true; }

    void itemOpennessChanged(bool open) override {
        if (! open || kind != Kind::folder || getNumSubItems() > 0)
            return;
        juce::Array<File> folders, files;
        for (const auto& entry : juce::RangedDirectoryIterator(file, false, "*", File::findFilesAndDirectories | File::ignoreHiddenFiles)) {
            const auto f = entry.getFile();
            if (f.isDirectory())
                folders.add(f);
            else if (browser.session.samples().canRead(f) || f.hasFileExtension(".mid;.midi;.sonarium"))
                files.add(f);
        }
        for (auto* list : { &folders, &files }) {
            list->sort();
            for (const auto& f : *list)
                addSubItem(forFile(browser, f).release());
        }
        if (getNumSubItems() == 0)
            addSubItem(new Node(browser, Kind::item, "(no sounds)", Icon::count));
    }

    void paintItem(juce::Graphics& g, int w, int h) override {
        const auto& t = Theme::of(browser);
        const Rectangle<float> r(0.0f, 0.0f, (float) w, (float) h);
        if (isSelected())
            paint::selection(g, r, t, false);
        else if (hovered)
            paint::selection(g, r, t, true);
        icons::draw(g, icon, Rectangle<float>(3.0f, ((float) h - 16.0f) * 0.5f, 16.0f, 16.0f), t);
        g.setFont(Theme::font(12.0f, kind == Kind::group));
        g.setColour(icon == Icon::count ? t.textFaint : t.text);
        g.drawText(title, r.withTrimmedLeft(24.0f).withTrimmedRight(2.0f), juce::Justification::centredLeft);
    }

    void itemClicked(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu())
            browser.showMenu(item.value_or(DragItem {}), removable ? file : File());
        else if (kind != Kind::item)
            setOpen(! isOpen());
        else if (item)
            browser.select(*item);
    }
    void itemDoubleClicked(const juce::MouseEvent&) override { if (item) browser.activate(*item); }
    juce::var getDragSourceDescription() override { return item && item->type != DragItem::Type::project ? item->toVar() : juce::var(); }
    juce::String getTooltip() override { return item && item->type == DragItem::Type::sample ? title + ": double click to add as a channel, or drag it" : juce::String(); }

    Browser& browser;
    Kind kind;
    juce::String title;
    Icon icon;
    File file;
    std::optional<DragItem> item;
    bool hovered = false, removable = false;
};

// ---- Browser ----

Browser::Browser(Shell& s) : Panel(s) {
    setName("Browser");
    filter.setTextToShowWhenEmpty("Search sounds", theme().textFaint);
    filter.setFont(Theme::font(12.0f));
    filter.setIndents(6, 4);
    filter.onTextChange = [this] { search(filter.getText().trim()); };
    filter.onEscapeKey = [this] { filter.clear(); search({}); shell.component().grabKeyboardFocus(); };
    addAndMakeVisible(filter);
    addFolderButton.onClick = [this] { addFolder(); };
    refreshButton.onClick = [this] { session.samples().refresh(); refresh(); };
    addAndMakeVisible(addFolderButton);
    addAndMakeVisible(refreshButton);
    previewToggle.setToggleState(session.preferences().values().getBoolValue("previewOnClick", true), juce::dontSendNotification);
    previewToggle.setTooltip("Play sounds when they are clicked");
    previewToggle.setWantsKeyboardFocus(false);
    previewToggle.onClick = [this] { session.preferences().values().setValue("previewOnClick", previewToggle.getToggleState()); };
    addAndMakeVisible(previewToggle);
    tree.setRootItemVisible(false);
    tree.setDefaultOpenness(false);
    tree.setIndentSize(14);
    addAndMakeVisible(tree);
    addAndMakeVisible(wave);
    refresh();
}

Browser::~Browser() {
    ++*searchSerial;
    tree.setRootItem(nullptr);
}

void Browser::lookAndFeelChanged() {
    filter.applyColourToAllText(theme().text);
    filter.setTextToShowWhenEmpty("Search sounds", theme().textFaint);
}

void Browser::refresh() {
    if (const auto text = filter.getText().trim(); text.isNotEmpty() && root != nullptr) { // keep showing results
        search(text);
        return;
    }
    const auto openness = tree.getRootItem() != nullptr && filter.isEmpty() ? tree.getOpennessState(true) : nullptr;
    auto top = std::make_unique<Node>(*this, Node::Kind::group, "root", Icon::folder);

    auto sounds = std::make_unique<Node>(*this, Node::Kind::folder, "Sonarium sounds", Icon::bubble);
    sounds->file = FactoryContent::folder();
    auto* soundsNode = sounds.get();
    top->addSubItem(sounds.release());

    for (const auto& path : session.preferences().sampleFolders()) {
        const File folder(path);
        auto node = Node::forFile(*this, folder);
        node->kind = Node::Kind::folder;
        node->icon = Icon::folder;
        node->item.reset();
        node->removable = true;
        node->title = folder.getFileName() + (folder.isDirectory() ? "" : " (not found)");
        top->addSubItem(node.release());
    }
    const auto addDevices = [&](const char* title, Icon icon, DeviceType::Kind kind, DragItem::Type type) {
        auto group = std::make_unique<Node>(*this, Node::Kind::group, title, icon);
        for (const auto& device : deviceTypes())
            if (device.kind == kind) {
                auto node = std::make_unique<Node>(*this, Node::Kind::item, device.name, device.id == "sampler" ? Icon::drum : icon);
                node->item = DragItem { type, device.id };
                group->addSubItem(node.release());
            }
        for (const auto& plugin : shell.plugins(kind == DeviceType::Kind::instrument)) {
            auto node = std::make_unique<Node>(*this, Node::Kind::item, plugin.name, Icon::plugin);
            node->item = DragItem { type, plugin.id, 0, plugin.name };
            group->addSubItem(node.release());
        }
        top->addSubItem(group.release());
    };
    addDevices("Instruments", Icon::synth, DeviceType::Kind::instrument, DragItem::Type::instrument);
    addDevices("Effects", Icon::effect, DeviceType::Kind::effect, DragItem::Type::effect);

    auto projects = std::make_unique<Node>(*this, Node::Kind::group, "Projects", Icon::projectFile);
    auto demo = std::make_unique<Node>(*this, Node::Kind::item, "Demo song: Aqua Meadow", Icon::projectFile);
    demo->item = DragItem { DragItem::Type::project, "demo" };
    projects->addSubItem(demo.release());
    for (const auto& path : session.preferences().recentFiles())
        if (File(path).existsAsFile())
            projects->addSubItem(Node::forFile(*this, File(path)).release());
    top->addSubItem(projects.release());

    tree.setRootItem(top.get());
    root = std::move(top);
    root->setOpen(true);
    if (openness != nullptr) {
        tree.restoreOpennessState(*openness, false);
    } else {
        soundsNode->setOpen(true);
        if (auto* drums = soundsNode->getSubItem(0))
            drums->setOpen(true);
    }
}

void Browser::search(const juce::String& text) {
    const int serial = ++*searchSerial;
    if (text.isEmpty()) {
        tree.setRootItem(nullptr);
        refresh();
        return;
    }
    juce::Array<File> folders { FactoryContent::folder() };
    for (const auto& path : session.preferences().sampleFolders())
        folders.add(File(path));
    // Folders can hold many thousands of files, so the search runs in the background.
    worker.addJob([safe = SafePointer(this), folders, serial, counter = searchSerial, words = juce::StringArray::fromTokens(text, true), wildcard = session.samples().supportedWildcard()] {
        juce::Array<File> found;
        for (const auto& folder : folders)
            for (const auto& entry : juce::RangedDirectoryIterator(folder, true, wildcard, File::findFiles | File::ignoreHiddenFiles, File::FollowSymlinks::no)) {
                if (*counter != serial)
                    return;
                const auto name = entry.getFile().getFileName();
                if (std::all_of(words.begin(), words.end(), [&](const auto& w) { return name.containsIgnoreCase(w); }))
                    found.add(entry.getFile());
                if (found.size() >= 300)
                    break;
            }
        juce::MessageManager::callAsync([safe, serial, found] { if (safe) safe->showResults(serial, found); });
    });
}

void Browser::showResults(int serial, const juce::Array<File>& files) {
    if (serial != *searchSerial)
        return;
    auto top = std::make_unique<Node>(*this, Node::Kind::group, "results", Icon::folder);
    for (const auto& f : files)
        top->addSubItem(Node::forFile(*this, f).release());
    if (files.isEmpty())
        top->addSubItem(new Node(*this, Node::Kind::item, "Nothing found", Icon::count));
    tree.setRootItem(top.get());
    root = std::move(top);
    root->setOpen(true);
}

void Browser::select(const DragItem& item) {
    if (item.type != DragItem::Type::sample)
        return;
    wave.path = item.value;
    wave.repaint();
    if (previewToggle.getToggleState())
        session.previewSample(item.value);
}

void Browser::activate(const DragItem& item) {
    switch (item.type) {
        case DragItem::Type::sample: session.addSampleChannel(item.value); break;
        case DragItem::Type::project: shell.openProjectFile(item.value == "demo" ? File() : File(item.value)); break;
        case DragItem::Type::midi: {
            const auto result = session.importMidi(File(item.value));
            if (result.failed())
                session.post(result.getErrorMessage(), true);
            break;
        }
        case DragItem::Type::instrument: {
            const bool plugin = item.label.isNotEmpty();
            const auto result = plugin ? session.run("channel.add", makeArgs({ { "instrument", "plugin" }, { "name", item.label }, { "pluginId", item.value }, { "pluginName", item.label } }))
                                       : session.run("channel.add", makeArgs({ { "instrument", item.value } }));
            if (result.ok())
                session.selectChannel(result.id());
            break;
        }
        case DragItem::Type::effect:
            if (item.label.isNotEmpty())
                session.run("effect.add", makeArgs({ { "track", session.currentMixerTrack() }, { "type", "plugin" }, { "pluginId", item.value }, { "pluginName", item.label } }));
            else
                session.run("effect.add", makeArgs({ { "track", session.currentMixerTrack() }, { "type", item.value } }));
            break;
        case DragItem::Type::pattern:
        case DragItem::Type::automation:
        case DragItem::Type::device: break;
    }
}

void Browser::showMenu(const DragItem& item, const File& rootFolder) {
    juce::PopupMenu menu;
    if (rootFolder != File()) {
        menu.addItem("Remove folder from the browser", [this, rootFolder] {
            auto folders = session.preferences().sampleFolders();
            folders.removeString(rootFolder.getFullPathName());
            session.preferences().setSampleFolders(folders);
            refresh();
        });
        menu.addItem("Show in Explorer", rootFolder.isDirectory(), false, [rootFolder] { rootFolder.startAsProcess(); });
    } else if (item.value.isNotEmpty()) {
        const char* use = item.type == DragItem::Type::sample ? "Add as a channel" : item.type == DragItem::Type::effect ? "Add to the selected mixer track"
                        : item.type == DragItem::Type::project ? "Open" : item.type == DragItem::Type::midi ? "Import" : "Add";
        menu.addItem(use, [this, item] { activate(item); });
        if (item.type == DragItem::Type::sample) {
            const auto file = FactoryContent::resolve(item.value);
            menu.addItem("Show in Explorer", file.existsAsFile(), false, [file] { file.revealToUser(); });
        }
    }
    menu.addSeparator();
    menu.addItem("Add folder...", [this] { addFolder(); });
    menu.addItem("Refresh", [this] { refresh(); });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(tree).withMousePosition());
}

void Browser::addFolder() {
    chooser = std::make_unique<juce::FileChooser>("Choose a folder with sounds", File::getSpecialLocation(File::userMusicDirectory));
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this](const juce::FileChooser& c) {
        if (c.getResult().isDirectory()) {
            auto folders = session.preferences().sampleFolders();
            folders.addIfNotAlreadyThere(c.getResult().getFullPathName(), true);
            session.preferences().setSampleFolders(folders);
            refresh();
        }
    });
}

void Browser::frame() {
    // Highlight the row under the mouse
    const auto pointer = tree.getMouseXYRelative();
    auto* under = tree.isMouseOver(true) ? static_cast<Node*>(tree.getItemAt(pointer.y)) : nullptr;
    static_assert(std::is_base_of_v<juce::TreeViewItem, Node>);
    if (under != nullptr ? under->hovered : ! anyHovered)
        return;
    anyHovered = under != nullptr;
    const std::function<void(juce::TreeViewItem*)> clear = [&](juce::TreeViewItem* i) {
        auto* node = static_cast<Node*>(i);
        if (node->hovered) {
            node->hovered = false;
            node->repaintItem();
        }
        for (int n = 0; n < i->getNumSubItems(); ++n)
            clear(i->getSubItem(n));
    };
    if (root != nullptr)
        clear(root.get());
    if (under != nullptr) {
        under->hovered = true;
        under->repaintItem();
    }
}

void Browser::Wave::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    paint::lcd(g, getLocalBounds().toFloat(), t);
    if (path.isEmpty())
        return;
    const auto sample = browser.session.samples().get(path);
    if (sample == nullptr)
        return;
    drawWaveform(g, getLocalBounds().toFloat().reduced(4.0f, 3.0f), *sample, 0.0, 1.0, t.lcdText.withAlpha(0.9f));
    g.setFont(Theme::font(10.0f));
    g.setColour(t.lcdDim);
    g.drawText(juce::String(sample->seconds(), 2) + " s, " + juce::String(sample->sampleRate / 1000.0, 1) + " kHz" + (sample->audio.getNumChannels() > 1 ? ", stereo" : ", mono"),
               getLocalBounds().reduced(6, 2), juce::Justification::bottomRight);
}

void Browser::Wave::mouseDown(const juce::MouseEvent&) {
    if (path.isNotEmpty())
        browser.session.previewSample(path);
}

void Browser::paint(juce::Graphics& g) {
    const auto& t = theme();
    shell.backdrop().paintGlass(g, getLocalBounds(), shell.component().getLocalPoint(this, juce::Point<int>()));
    g.fillAll(t.glassStrong.withMultipliedAlpha(t.aero ? 0.88f : 0.8f));
    paint::toolbar(g, getLocalBounds().withHeight(32), t);
    g.setColour(t.frameLine.withMultipliedAlpha(0.7f));
    g.fillRect(getWidth() - 1, 0, 1, getHeight());
}

void Browser::resized() {
    auto r = getLocalBounds().withTrimmedRight(1);
    auto top = r.removeFromTop(32).reduced(4, 4);
    refreshButton.setBounds(top.removeFromRight(24));
    addFolderButton.setBounds(top.removeFromRight(24));
    top.removeFromRight(3);
    filter.setBounds(top);
    auto bottom = r.removeFromBottom(76).reduced(4, 3);
    previewToggle.setBounds(bottom.removeFromBottom(20));
    bottom.removeFromBottom(2);
    wave.setBounds(bottom);
    tree.setBounds(r.reduced(2, 2));
}

} // namespace sonarium
