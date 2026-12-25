#include "modules/Panels.h"
#include "modules/plugins/PluginParameters.h"
#include "project/FactoryContent.h"
#include "ui/components/Controls.h"
#include "ui/components/DragItem.h"
#include "ui/components/Timeline.h"

namespace sonarium {
namespace {

constexpr int rowHeight = 31, controlsWidth = 208;

/** Notes that the step grid can show without hiding anything: single steps on C5. */
bool isStepData(const NoteList& notes) {
    return std::all_of(notes.begin(), notes.end(), [](const Note& n) { return n.key == 60 && n.length == ticksPerStep && n.start % ticksPerStep == 0; });
}

class Rack;

/** The steps of one channel, or a small view of its piano roll. */
class StepGrid : public juce::Component, public juce::SettableTooltipClient {
public:
    StepGrid(Rack& r, Id id) : rack(r), channel(id) { setComponentID("steps" + juce::String(id)); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void refresh();
    void showPlaying(int step);
    juce::Rectangle<int> stepBounds(int step) const;

private:
    void editAt(const juce::MouseEvent&);
    const NoteList& notes() const;

    Rack& rack;
    Id channel;
    int playing = -1, lastStep = -1;
    bool drawing = false;
    juce::String gesture;
};

class ChannelRow : public juce::Component, public juce::DragAndDropTarget {
public:
    ChannelRow(Rack&, Id channel);
    void refresh();
    void paint(juce::Graphics&) override;
    void resized() override;
    void frame(int step);
    void showMenu();

    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override { dropping = true; repaint(); }
    void itemDragExit(const SourceDetails&) override { dropping = false; repaint(); }
    void itemDropped(const SourceDetails&) override;

    const Id id;
    StepGrid steps;

private:
    /** The channel's name: click to select, double click to open its editor. */
    struct NameButton : juce::Component, juce::SettableTooltipClient {
        explicit NameButton(ChannelRow& r) : row(r) {
            setTooltip("Click to select, double click to open the instrument, right click for more");
            setRepaintsOnMouseActivity(true);
        }
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDoubleClick(const juce::MouseEvent&) override;
        ChannelRow& row;
    };
    const Channel* channel() const;
    void set(const char* name, juce::var value, const juce::String& key = {});

    Rack& rack;
    MuteLight light;
    ValueControl pan { ValueControl::Style::knob, panSpec() }, volume { ValueControl::Style::knob, volumeSpec() };
    ValueControl route;
    NameButton name { *this };
    LevelMeter meter { 1, true };
    std::unique_ptr<juce::FileChooser> chooser;
    bool dropping = false;
};

class Rack : public Panel, public juce::DragAndDropTarget {
public:
    explicit Rack(Shell& s) : Panel(s) {
        setName("Channel rack");
        setOpaque(true);
        length.setTitle("Pattern length");
        length.setTooltip("Length of the pattern in steps");
        length.formatter = [](float v) { return juce::String(juce::roundToInt(v)); };
        length.onChange = [this](float v, const juce::String& key) { session.run("pattern.set", makeArgs({ { "pattern", session.currentPattern() }, { "steps", juce::roundToInt(v) } }), key); };
        swing.setTooltip("Swing: delays every second step");
        swing.onChange = [this](float v, const juce::String& key) { session.run("project.set", makeArgs({ { "swing", v } }), key); };
        velocities.onClick = [this] {
            velocities.setToggleState(! velocities.getToggleState(), juce::dontSendNotification);
            for (auto& r : rows)
                r->steps.repaint();
        };
        lengthLabel.setText("Steps", juce::dontSendNotification);
        swingLabel.setText("Swing", juce::dontSendNotification);
        for (auto* l : { &lengthLabel, &swingLabel }) {
            l->setFont(Theme::font(11.5f));
            l->setJustificationType(juce::Justification::centredRight);
            addAndMakeVisible(*l);
        }
        add.onClick = [this] { showAddMenu(); };
        view.setViewedComponent(&list, false);
        view.setScrollBarsShown(true, false);
        horizontal.setAutoHide(false);
        horizontalListener.owner = this;
        horizontal.addListener(&horizontalListener);
        for (auto* c : std::initializer_list<juce::Component*> { &length, &swing, &velocities, &view, &horizontal })
            addAndMakeVisible(*c);
        list.addAndMakeVisible(add);
        setSize(480, 320);
        rebuild();
    }

    bool showsVelocities() const { return velocities.getToggleState(); }
    int numSteps() const { const auto* p = session.project().findPattern(session.currentPattern()); return p != nullptr ? juce::jmax(p->steps, patternLength(session.project(), p->id) / ticksPerStep) : 16; }
    int stepWidth() const { return juce::jlimit(12, 28, (view.getMaximumVisibleWidth() - controlsWidth - 6) / juce::jmax(1, numSteps())); }
    int firstPixel() const { return horizontal.isVisible() ? juce::roundToInt(horizontal.getCurrentRangeStart()) : 0; }

    void projectChanged(const Project& before, const Project& now) override {
        const bool same = before.channels.size() == now.channels.size() && std::equal(now.channels.begin(), now.channels.end(), before.channels.begin(), [](const auto& a, const auto& b) { return a.id == b.id; });
        if (! same)
            rebuild();
        else
            refresh();
    }
    void selectionChanged() override { refresh(); }
    void samplesChanged() override { refresh(); }

    void frame() override {
        int step = -1;
        if (session.isPlaying())
            if (const auto position = patternPosition(session))
                step = (int) *position / ticksPerStep;
        for (auto& r : rows)
            r->frame(step);
    }

    void paint(juce::Graphics& g) override {
        const auto& t = theme();
        g.fillAll(t.surfaceSunken);
        paint::toolbar(g, getLocalBounds().withHeight(29), t);
    }
    void resized() override {
        auto r = getLocalBounds();
        auto bar = r.removeFromTop(29).reduced(5, 3);
        lengthLabel.setBounds(bar.removeFromLeft(36));
        length.setBounds(bar.removeFromLeft(44));
        bar.removeFromLeft(8);
        swingLabel.setBounds(bar.removeFromLeft(38));
        swing.setBounds(bar.removeFromLeft(80));
        velocities.setBounds(bar.removeFromRight(velocities.idealWidth(23)));
        horizontal.setBounds(r.removeFromBottom(horizontal.isVisible() ? getLookAndFeel().getDefaultScrollbarWidth() : 0).withTrimmedLeft(controlsWidth));
        view.setBounds(r);
        layoutRows();
    }

    bool isInterestedInDragSource(const SourceDetails& d) override {
        const auto item = DragItem::from(d);
        return item && (item->type == DragItem::Type::sample || item->type == DragItem::Type::instrument);
    }
    void itemDropped(const SourceDetails& d) override {
        const auto item = DragItem::from(d);
        if (item->type == DragItem::Type::sample)
            session.addSampleChannel(item->value);
        else
            addInstrument(item->value, item->label);
    }
    void addInstrument(const juce::String& type, const juce::String& pluginName) {
        const auto result = pluginName.isNotEmpty()
                              ? session.run("channel.add", makeArgs({ { "instrument", "plugin" }, { "name", pluginName }, { "pluginId", type }, { "pluginName", pluginName } }))
                              : session.run("channel.add", makeArgs({ { "instrument", type } }));
        if (result.ok())
            session.selectChannel(result.id());
    }

    Shell& mainShell() { return shell; }
    Session& current() { return session; }

private:
    struct ScrollListener : juce::ScrollBar::Listener {
        void scrollBarMoved(juce::ScrollBar*, double) override { for (auto& r : owner->rows) r->steps.repaint(); }
        Rack* owner = nullptr;
    };

    void rebuild() {
        rows.clear();
        for (const auto& c : session.project().channels) {
            rows.push_back(std::make_unique<ChannelRow>(*this, c.id));
            list.addAndMakeVisible(*rows.back());
        }
        resized();
        refresh();
    }
    void refresh() {
        const auto& p = session.project();
        if (const auto* pattern = p.findPattern(session.currentPattern()))
            length.setValue((float) pattern->steps);
        swing.setValue(p.swing);
        const int needed = numSteps() * stepWidth(), space = view.getMaximumVisibleWidth() - controlsWidth - 4;
        const bool scrolls = needed > space;
        if (scrolls != horizontal.isVisible()) {
            horizontal.setVisible(scrolls);
            resized();
        }
        horizontal.setRangeLimits(0.0, needed);
        horizontal.setCurrentRange(horizontal.getCurrentRangeStart(), space);
        horizontal.setSingleStepSize(stepWidth() * 4);
        for (auto& r : rows)
            r->refresh();
    }
    void layoutRows() {
        const int w = view.getMaximumVisibleWidth();
        int y = 3;
        for (auto& r : rows) {
            r->setBounds(0, y, w, rowHeight);
            y += rowHeight;
        }
        add.setBounds(6, y + 4, 120, 24);
        list.setSize(w, juce::jmax(y + 34, view.getMaximumVisibleHeight()));
    }
    void showAddMenu() {
        juce::PopupMenu menu;
        menu.addCommandItem(&shell.commands(), app::addSampler, {}, icons::create(Icon::drum, theme()));
        menu.addCommandItem(&shell.commands(), app::addSynth, {}, icons::create(Icon::synth, theme()));
        const auto plugins = shell.plugins(true);
        if (! plugins.empty())
            menu.addSeparator();
        for (const auto& p : plugins)
            menu.addItem(juce::PopupMenu::Item(p.name).setImage(icons::create(Icon::plugin, theme())).setAction([this, p] { addInstrument(p.id, p.name); }));
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(add));
    }

    static ParamSpec lengthSpec() { return { "steps", "Steps", 1, 256, 16, "", ParamSpec::Scale::integer, {} }; }
    static ParamSpec swingSpec() { return { "swing", "Swing", 0, 1, 0, "%", ParamSpec::Scale::linear, {} }; }

    juce::Label lengthLabel, swingLabel;
    ValueControl length { ValueControl::Style::number, lengthSpec() }, swing { ValueControl::Style::slider, swingSpec() };
    ToolButton velocities { "Velocities", Icon::mixer, "Show and edit how hard each step is played", true };
    juce::Component list;
    juce::Viewport view;
    juce::ScrollBar horizontal { false };
    ScrollListener horizontalListener;
    ToolButton add { "Add channel", Icon::plus, "Add an instrument, or drop a sound here", true };
    std::vector<std::unique_ptr<ChannelRow>> rows;
};

// ---- StepGrid ----

const NoteList& StepGrid::notes() const {
    static const NoteList none;
    const auto& s = rack.current();
    const auto* pattern = s.project().findPattern(s.currentPattern());
    return pattern != nullptr ? pattern->notesFor(channel) : none;
}

juce::Rectangle<int> StepGrid::stepBounds(int step) const {
    const int w = rack.stepWidth();
    return { step * w - rack.firstPixel(), 0, w, getHeight() };
}

void StepGrid::refresh() {
    setTooltip(isStepData(notes()) ? "Click or drag to set steps; right button clears them" : "This channel plays from the piano roll. Click to open it");
    repaint();
}

void StepGrid::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    const auto& list = notes();
    const int steps = rack.numSteps();
    const auto* c = rack.current().project().findChannel(channel);
    if (c == nullptr)
        return;
    const auto colour = juce::Colour(c->colour);

    if (! isStepData(list)) {
        const auto r = juce::Rectangle<int>(-rack.firstPixel(), 0, steps * rack.stepWidth(), getHeight()).reduced(0, 3).toFloat();
        g.setColour(t.dark ? t.gridShade : t.surface);
        g.fillRoundedRectangle(r, 3.0f);
        g.setColour(t.line);
        g.drawRoundedRectangle(r.reduced(0.5f), 3.0f, 1.0f);
        int low = 127, high = 0;
        for (const auto& n : list) {
            low = juce::jmin(low, n.key);
            high = juce::jmax(high, n.key);
        }
        const float unit = (r.getHeight() - 6.0f) / (float) juce::jmax(6, high - low + 1), scale = (float) rack.stepWidth() / (float) ticksPerStep;
        g.setColour(colour.interpolatedWith(t.dark ? juce::Colours::white : juce::Colours::black, 0.15f));
        for (const auto& n : list)
            g.fillRect(r.getX() + (float) n.start * scale, r.getBottom() - 3.0f - (float) (n.key - low + 1) * unit, juce::jmax(1.5f, (float) n.length * scale - 1.0f), juce::jmax(1.5f, unit - 0.5f));
        if (playing >= 0) {
            g.setColour(t.playhead);
            g.fillRect(stepBounds(playing).withWidth(2));
        }
        return;
    }

    std::vector<float> velocity((size_t) steps, 0.0f);
    for (const auto& n : list)
        if (n.start / ticksPerStep < steps)
            velocity[(size_t) (n.start / ticksPerStep)] = n.velocity;
    const auto clip = g.getClipBounds();
    for (int i = 0; i < steps; ++i) {
        const auto cell = stepBounds(i);
        if (! cell.intersects(clip))
            continue;
        const auto r = cell.toFloat().reduced(1.5f, 3.0f);
        const bool on = velocity[(size_t) i] > 0.0f, alternate = (i / stepsPerBeat) % 2 != 0;
        const float radius = t.aero || t.black ? 2.5f : juce::jmin(6.0f, r.getWidth() * 0.35f);
        if (rack.showsVelocities()) {
            g.setColour(alternate ? t.gridShade.darker(0.04f) : t.gridBack);
            g.fillRoundedRectangle(r, radius);
            if (on) {
                const auto bar = r.withTop(r.getBottom() - r.getHeight() * velocity[(size_t) i]);
                paint::block(g, bar, colour, t, i == playing, 1.5f);
            }
            g.setColour(t.line);
            g.drawRoundedRectangle(r.reduced(0.5f), radius, 1.0f);
            continue;
        }
        const auto off = alternate ? t.stepOffAlternate : t.stepOff;
        auto body = on ? colour.interpolatedWith(juce::Colours::white, t.dark ? 0.05f : 0.10f) : off;
        if (on)
            body = body.withMultipliedSaturation(0.65f + 0.35f * velocity[(size_t) i]);
        if (i == playing)
            body = body.interpolatedWith(on ? juce::Colours::white : t.playhead, on ? 0.55f : 0.30f);
        if (t.black) {
            g.setColour(body);
            g.fillRoundedRectangle(r, radius);
            if (! on) {
                g.setColour(t.stepLine);
                g.drawRoundedRectangle(r.reduced(0.5f), radius, 0.8f);
            }
            continue;
        }
        if (on) { // lit from within
            g.setColour(colour.withAlpha(0.30f));
            g.fillRoundedRectangle(r.expanded(1.2f), radius + 1.0f);
        }
        juce::ColourGradient fill(body.brighter(on ? 0.45f : 0.25f), 0.0f, r.getY(), body.darker(on ? 0.10f : 0.06f), 0.0f, r.getBottom(), false);
        if (t.aero) {
            fill.addColour(0.48, body.brighter(on ? 0.12f : 0.1f));
            fill.addColour(0.52, body.darker(on ? 0.05f : 0.04f));
        }
        g.setGradientFill(fill);
        g.fillRoundedRectangle(r, radius);
        g.setColour(juce::Colours::white.withAlpha(t.dark ? 0.12f : 0.6f));
        g.drawRoundedRectangle(r.reduced(1.0f), radius - 0.5f, 0.8f);
        g.setColour(on ? colour.darker(0.6f) : t.stepLine);
        g.drawRoundedRectangle(r, radius, 0.9f);
    }
}

void StepGrid::showPlaying(int step) {
    if (step == playing)
        return;
    for (int s : { playing, step })
        if (s >= 0)
            repaint(stepBounds(s));
    playing = step;
}

void StepGrid::mouseDown(const juce::MouseEvent& e) {
    auto& s = rack.current();
    s.selectChannel(channel);
    if (! isStepData(notes())) {
        if (! e.mods.isPopupMenu())
            rack.mainShell().showPanel(PanelType::pianoRoll);
        return;
    }
    gesture = s.newGesture();
    lastStep = -1;
    const int step = (e.x + rack.firstPixel()) / rack.stepWidth();
    drawing = ! e.mods.isPopupMenu() && (rack.showsVelocities() || std::none_of(notes().begin(), notes().end(), [&](const Note& n) { return n.start / ticksPerStep == step; }));
    editAt(e);
}

void StepGrid::mouseDrag(const juce::MouseEvent& e) {
    if (gesture.isNotEmpty() && isStepData(notes()))
        editAt(e);
}

void StepGrid::editAt(const juce::MouseEvent& e) {
    auto& s = rack.current();
    const int step = (e.x + rack.firstPixel()) / rack.stepWidth();
    if (step < 0 || step >= rack.numSteps() || (step == lastStep && ! rack.showsVelocities()))
        return;
    lastStep = step;
    const bool on = std::any_of(notes().begin(), notes().end(), [&](const Note& n) { return n.start / ticksPerStep == step; });
    if (! drawing && ! on)
        return;
    auto args = makeArgs({ { "pattern", s.currentPattern() }, { "channel", channel }, { "step", step }, { "on", drawing } });
    if (drawing && rack.showsVelocities())
        args.getDynamicObject()->setProperty("velocity", juce::jlimit(0.05f, 1.0f, 1.0f - (e.position.y - 3.0f) / (float) (getHeight() - 6)));
    else if (drawing && on)
        return;
    s.run("step.set", args, gesture);
}

// ---- ChannelRow ----

static ParamSpec routeSpec() { return { "route", "Mixer track", 0, 999, 0, "", ParamSpec::Scale::integer, {} }; }

ChannelRow::ChannelRow(Rack& r, Id channelId) : id(channelId), steps(r, channelId), rack(r), route(ValueControl::Style::number, routeSpec()) {
    light.setComponentID("mute" + juce::String(id));
    volume.setComponentID("volume" + juce::String(id));
    light.onMute = [this](bool on) { set("mute", on); };
    light.onSolo = [this](bool on) { set("solo", on); };
    pan.setTooltip("Channel panning");
    volume.setTooltip("Channel volume");
    route.setTooltip("Mixer track");
    pan.onChange = [this](float v, const juce::String& key) { set("pan", v, key); };
    volume.onChange = [this](float v, const juce::String& key) { set("volume", v, key); };
    route.formatter = [](float v) { return v < 0.5f ? juce::String("M") : juce::String(juce::roundToInt(v)); };
    route.onChange = [this](float v, const juce::String& key) {
        const auto& mixer = rack.current().project().mixer;
        set("mixerTrack", mixer[(size_t) juce::jlimit(0, (int) mixer.size() - 1, juce::roundToInt(v))].id, key);
    };
    pan.onMenu = [this](juce::PopupMenu& m) { rack.mainShell().addControlItems(m, id, "pan"); };
    volume.onMenu = [this](juce::PopupMenu& m) { rack.mainShell().addControlItems(m, id, "volume"); };
    for (auto* c : std::initializer_list<juce::Component*> { &light, &pan, &volume, &route, &name, &meter, &steps })
        addAndMakeVisible(*c);
}

const Channel* ChannelRow::channel() const { return rack.current().project().findChannel(id); }

void ChannelRow::set(const char* property, juce::var value, const juce::String& key) {
    rack.current().run("channel.set", makeArgs({ { "channel", id }, { property, std::move(value) } }), key);
}

void ChannelRow::refresh() {
    const auto* c = channel();
    if (c == nullptr)
        return;
    light.set(c->mute, c->solo);
    pan.setValue(c->pan);
    volume.setValue(c->volume);
    const auto& mixer = rack.current().project().mixer;
    for (size_t i = 0; i < mixer.size(); ++i)
        if (mixer[i].id == c->mixerTrack)
            route.setValue((float) i);
    name.repaint();
    steps.refresh();
}

void ChannelRow::frame(int step) {
    if (auto* state = rack.current().audioEngine().channelState(id))
        meter.push(state->meter.take());
    steps.showPlaying(step);
}

void ChannelRow::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    if (rack.current().currentChannel() == id) {
        g.setColour(t.accentSoft);
        g.fillRect(getLocalBounds().withWidth(controlsWidth - 2));
    }
    if (dropping) {
        g.setColour(t.accentBright);
        g.drawRect(getLocalBounds(), 2);
    }
}

void ChannelRow::resized() {
    auto r = getLocalBounds().reduced(3, 0);
    light.setBounds(r.removeFromLeft(17));
    pan.setBounds(r.removeFromLeft(25).withSizeKeepingCentre(24, 24));
    volume.setBounds(r.removeFromLeft(25).withSizeKeepingCentre(24, 24));
    r.removeFromLeft(2);
    route.setBounds(r.removeFromLeft(25).withSizeKeepingCentre(25, 19));
    r.removeFromLeft(3);
    name.setBounds(r.removeFromLeft(96).reduced(0, 3));
    meter.setBounds(r.removeFromLeft(7).reduced(1, 4));
    steps.setBounds(getLocalBounds().withTrimmedLeft(controlsWidth));
}

void ChannelRow::NameButton::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    const auto* c = row.channel();
    if (c == nullptr)
        return;
    auto r = getLocalBounds().toFloat();
    const bool selected = row.rack.current().currentChannel() == row.id;
    paint::button(g, r, t, isMouseOver() ? paint::ButtonState::hover : paint::ButtonState::normal);
    g.setColour(juce::Colour(c->colour));
    g.fillRoundedRectangle(r.reduced(2.5f).withWidth(4.0f), 1.5f);
    if (selected) {
        g.setColour(t.accentBright);
        g.drawRoundedRectangle(r.reduced(1.0f), t.radiusSmall, 1.6f);
    }
    const auto* sample = row.rack.current().project().findSample(c->sample);
    const bool missing = sample != nullptr && row.rack.current().samples().state(sample->path) == SampleLibrary::State::missing;
    g.setFont(Theme::font(12.0f));
    g.setColour(missing ? t.danger : c->mute ? t.textFaint : t.text);
    g.drawFittedText(c->name, getLocalBounds().withTrimmedLeft(10).withTrimmedRight(3), juce::Justification::centredLeft, 1, 0.75f);
}

void ChannelRow::NameButton::mouseDown(const juce::MouseEvent& e) {
    row.rack.current().selectChannel(row.id);
    if (e.mods.isPopupMenu())
        row.showMenu();
}

void ChannelRow::NameButton::mouseDoubleClick(const juce::MouseEvent& e) {
    if (const auto* c = row.channel(); c != nullptr && ! e.mods.isPopupMenu())
        row.rack.mainShell().editDevice(c->instrument.id);
}

void ChannelRow::showMenu() {
    auto& s = rack.current();
    const auto& p = s.project();
    const auto* c = channel();
    if (c == nullptr)
        return;
    const auto& t = Theme::of(*this);
    juce::PopupMenu menu;
    const auto item = [&](const juce::String& text, Icon icon, std::function<void()> action, bool enabled = true) {
        menu.addItem(juce::PopupMenu::Item(text).setImage(icon != Icon::count ? icons::create(icon, t) : nullptr).setEnabled(enabled).setAction(std::move(action)));
    };
    item("Open " + c->instrument.displayName(), Icon::synth, [this, device = c->instrument.id] { rack.mainShell().editDevice(device); });
    item("Piano roll", Icon::pianoRoll, [this] { rack.mainShell().showPanel(PanelType::pianoRoll); });
    addPluginParameterItems(menu, rack.mainShell(), c->instrument);
    menu.addSeparator();
    item("Rename...", Icon::pencil, [this, current = c->name] { askForText(name, "Channel name", current, [this](const juce::String& n) { if (n.trim().isNotEmpty()) set("name", n.trim()); }); });
    menu.addSubMenu("Colour", colourMenu(c->colour, [this](juce::uint32 colour) { set("colour", colourToText(colour)); }));
    juce::PopupMenu pitch;
    pitch.addItem("Set... (" + displayValue(pitchSpec(), c->pitch) + ")", [this, current = c->pitch] {
        askForText(name, "Semitones, -24 to 24", juce::String(current, 2), [this, current](const juce::String& n) {
            set("pitch", parseValue(pitchSpec(), n, current));
        });
    });
    rack.mainShell().addControlItems(pitch, id, pitchSpec().id);
    menu.addSubMenu("Pitch", pitch);
    juce::PopupMenu groups;
    for (int g = 0; g <= maxCutGroup; ++g) {
        juce::StringArray others;
        for (const auto& x : p.channels)
            if (g != 0 && x.cutGroup == g && x.id != id)
                others.add(x.name);
        if (g <= 8 || g == c->cutGroup || ! others.isEmpty())
            groups.addItem(g == 0 ? juce::String("None") : "Group " + juce::String(g) + (others.isEmpty() ? juce::String() : "  (" + others.joinIntoString(", ") + ")"), true, g == c->cutGroup, [this, g] { set("cutGroup", g); });
    }
    menu.addSubMenu("Cut group", groups);
    juce::PopupMenu tracks;
    for (const auto& m : p.mixer)
        tracks.addItem(m.name, true, m.id == c->mixerTrack, [this, track = m.id] { set("mixerTrack", track); });
    menu.addSubMenu("Mixer track", tracks, true, icons::create(Icon::mixer, t));

    if (c->instrument.type == "sampler" || c->instrument.type == "slicer") {
        const auto* sample = p.findSample(c->sample);
        const bool missing = sample != nullptr && ! FactoryContent::resolve(sample->path).existsAsFile();
        item(missing ? "Locate the missing sample..." : "Replace sample...", Icon::audioFile, [this, missing, sampleId = c->sample] {
            chooser = std::make_unique<juce::FileChooser>("Choose a sound", juce::File(), rack.current().samples().supportedWildcard());
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, missing, sampleId](const juce::FileChooser& f) {
                if (f.getResult() == juce::File())
                    return;
                if (missing)
                    rack.current().run("sample.relink", makeArgs({ { "sample", sampleId }, { "path", f.getResult().getFullPathName() } }));
                else
                    set("sample", f.getResult().getFullPathName());
            });
        });
    }
    if (c->instrument.type == "sampler" && c->sample != 0)
        item("Slice this loop", Icon::slice, [this] {
            auto& target = rack.current();
            target.run("channel.setInstrument", makeArgs({ { "channel", id }, { "instrument", "slicer" } }));
            rack.mainShell().editDevice(target.project().findChannel(id)->instrument.id);
        });
    juce::PopupMenu fill;
    for (int every : { 1, 2, 4, 8 })
        fill.addItem(every == 1 ? juce::String("Every step") : "Every " + juce::String(every) + " steps", [this, every] {
            auto& target = rack.current();
            target.projectStore().beginTransaction("Fill steps");
            for (int step = 0; step < rack.numSteps(); ++step)
                target.run("step.set", makeArgs({ { "pattern", target.currentPattern() }, { "channel", id }, { "step", step }, { "on", step % every == 0 } }));
            target.projectStore().commitTransaction();
        });
    const auto* pattern = p.findPattern(s.currentPattern());
    const auto& notes = pattern->notesFor(id);
    menu.addSeparator();
    menu.addSubMenu("Fill steps", fill, isStepData(notes), icons::create(Icon::channelRack, t));
    item("Clear notes in this pattern", Icon::erase, [this] {
        auto& target = rack.current();
        std::vector<Id> ids;
        for (const auto& n : target.project().findPattern(target.currentPattern())->notesFor(id))
            ids.push_back(n.id);
        target.run("notes.remove", makeArgs({ { "pattern", target.currentPattern() }, { "channel", id }, { "ids", makeIdList(ids) } }));
    }, ! notes.empty());
    menu.addSeparator();
    const int index = (int) (c - p.channels.data());
    item("Move up", Icon::up, [this, index] { rack.current().run("channel.move", makeArgs({ { "channel", id }, { "index", index - 1 } })); }, index > 0);
    item("Move down", Icon::down, [this, index] { rack.current().run("channel.move", makeArgs({ { "channel", id }, { "index", index + 1 } })); }, index + 1 < (int) p.channels.size());
    item("Duplicate", Icon::plus, [this] { rack.current().run("channel.duplicate", makeArgs({ { "channel", id }, { "withNotes", true } })); });
    item("Delete channel", Icon::close, [this] { rack.current().run("channel.remove", makeArgs({ { "channel", id } })); });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(name).withMousePosition());
}

bool ChannelRow::isInterestedInDragSource(const SourceDetails& d) { return rack.isInterestedInDragSource(d); }

void ChannelRow::itemDropped(const SourceDetails& d) {
    dropping = false;
    repaint();
    const auto item = DragItem::from(d);
    auto& s = rack.current();
    s.selectChannel(id);
    if (item->type == DragItem::Type::sample) {
        const auto* c = channel();
        if (c->instrument.type == "sampler" || c->instrument.type == "slicer") {
            set("sample", item->value);
        } else {
            s.projectStore().beginTransaction("Replace instrument");
            s.run("channel.setInstrument", makeArgs({ { "channel", id }, { "instrument", "sampler" } }));
            set("sample", item->value);
            s.projectStore().commitTransaction();
        }
    } else if (item->label.isNotEmpty()) {
        s.run("channel.setInstrument", makeArgs({ { "channel", id }, { "instrument", "plugin" }, { "pluginId", item->value }, { "pluginName", item->label } }));
    } else {
        s.run("channel.setInstrument", makeArgs({ { "channel", id }, { "instrument", item->value } }));
    }
}

} // namespace

std::unique_ptr<Panel> createChannelRack(Shell& s) { return std::make_unique<Rack>(s); }

} // namespace sonarium
