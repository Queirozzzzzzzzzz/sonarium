#include "modules/Panels.h"
#include "modules/plugins/PluginParameters.h"
#include "ui/components/Controls.h"
#include "ui/components/DragItem.h"

namespace sonarium {
namespace {

constexpr int stripWidth = 66, rackWidth = 214, slotHeight = 23;

class Desk;

/** One mixer track. */
class Strip : public juce::Component, public juce::DragAndDropTarget {
public:
    Strip(Desk&, Id);
    void refresh();
    void frame();
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override { dropping = true; repaint(); }
    void itemDragExit(const SourceDetails&) override { dropping = false; repaint(); }
    void itemDropped(const SourceDetails&) override;

    const Id id;

private:
    const MixerTrack* track() const;
    void set(const char* name, const juce::var& value, const juce::String& key = {});
    void showMenu();
    void rename();

    Desk& desk;
    MuteLight light;
    ValueControl pan { ValueControl::Style::knob, panSpec() }, fader { ValueControl::Style::fader, volumeSpec() };
    LevelMeter meter { 2, true };
    bool dropping = false;
};

/** The routing, effects and sends of the selected track. */
class EffectRack : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient {
public:
    explicit EffectRack(Desk&);
    void refresh();
    /** Fills the view, or grows beyond it when there is more to show. */
    void fit(juce::Viewport& view) {
        const int needed = neededHeight(), height = view.getHeight();
        setSize(juce::jmax(0, view.getWidth() - (needed > height ? view.getScrollBarThickness() : 0)), juce::jmax(needed, height));
    }
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent& e) override { setHovered(slotAt(e.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { setHovered(-1); }
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragMove(const SourceDetails& d) override { setHovered(slotAt(d.localPosition.toInt())); }
    void itemDragExit(const SourceDetails&) override { setHovered(-1); }
    void itemDropped(const SourceDetails&) override;

private:
    const MixerTrack* track() const;
    juce::Rectangle<int> slotBounds(int i) const { return { 5, 58 + i * slotHeight, getWidth() - 10, slotHeight - 2 }; }
    int slotAt(juce::Point<int> p) const {
        for (int i = 0; i < maxEffects; ++i)
            if (slotBounds(i).contains(p) && p.y < sendsTop - 4)
                return i;
        return -1;
    }
    void setHovered(int i) { if (hovered != i) { hovered = i; repaint(); } }
    /** The height that shows every effect and send. */
    int neededHeight() const;
    void layoutSends();
    void showSendMenu();

    Desk& desk;
    juce::ComboBox output;
    struct SendRow { Id target; juce::String name; std::unique_ptr<ValueControl> amount; };
    std::vector<SendRow> sends;
    ToolButton addSend { "Add send...", Icon::plus, "Also send this track to another one, such as a shared reverb", true };
    int hovered = -1, sendsTop = 0;
    Id pressed = 0; // the effect that opens when the button is let go
    Id shownTrack = 0;
};

class Desk : public Panel {
public:
    explicit Desk(Shell& s) : Panel(s), rack(*this) {
        setName("Mixer");
        view.setViewedComponent(&list, false);
        view.setScrollBarsShown(false, true);
        addAndMakeVisible(view);
        rackView.setViewedComponent(&rack, false);
        rackView.setScrollBarsShown(true, false);
        addAndMakeVisible(rackView);
        add.onClick = [this] { shell.commands().invokeDirectly(app::addMixerTrack, true); };
        list.addAndMakeVisible(add);
        setSize(900, 280);
        rebuild();
    }

    void projectChanged(const Project& before, const Project& now) override {
        const bool same = before.mixer.size() == now.mixer.size() && std::equal(now.mixer.begin(), now.mixer.end(), before.mixer.begin(), [](const auto& a, const auto& b) { return a.id == b.id; });
        if (! same)
            rebuild();
        else
            refresh();
    }
    void selectionChanged() override {
        refresh();
        for (auto& s : strips)
            if (s->id == session.currentMixerTrack()) { // bring it into view
                const auto visible = view.getViewArea();
                if (s->getX() < visible.getX())
                    view.setViewPosition(s->getX(), 0);
                else if (s->getRight() > visible.getRight())
                    view.setViewPosition(s->getRight() - visible.getWidth(), 0);
            }
    }
    void frame() override { for (auto& s : strips) s->frame(); }
    void paint(juce::Graphics& g) override { g.fillAll(theme().surfaceSunken); }
    void resized() override {
        auto r = getLocalBounds();
        rackView.setBounds(r.removeFromRight(getWidth() > 420 ? rackWidth : 0));
        rack.fit(rackView);
        view.setBounds(r);
        layoutStrips();
    }
    bool canEdit(EditAction a) const override { return a == EditAction::remove && session.currentMixerTrack() != session.project().master().id; }
    void edit(EditAction a) override { if (a == EditAction::remove) session.run("mixer.remove", makeArgs({ { "track", session.currentMixerTrack() } })); }

    Session& current() { return session; }
    Shell& mainShell() { return shell; }

    void addEffect(Id track, const juce::String& type, const juce::String& pluginName, int index = -1) {
        auto args = makeArgs({ { "track", track }, { "type", pluginName.isNotEmpty() ? juce::String("plugin") : type } });
        if (pluginName.isNotEmpty()) {
            args.getDynamicObject()->setProperty("pluginId", type);
            args.getDynamicObject()->setProperty("pluginName", pluginName);
        }
        if (index >= 0)
            args.getDynamicObject()->setProperty("index", index);
        const auto result = session.run("effect.add", args);
        if (result.ok())
            shell.editDevice(result.id());
    }
    /** Moves an effect to another track or place, or copies it. */
    void placeEffect(Id effect, Id track, int index, bool copy) {
        auto args = makeArgs({ { "device", effect }, { "track", track } });
        if (index >= 0)
            args.getDynamicObject()->setProperty("index", index);
        session.run(copy ? "effect.duplicate" : "effect.move", args);
    }
    juce::PopupMenu trackMenu(Id without, std::function<void(Id)> choose) {
        juce::PopupMenu menu;
        for (const auto& m : session.project().mixer)
            if (m.id != without)
                menu.addItem(m.name, (int) m.effects.size() < maxEffects, false, [choose, id = m.id] { choose(id); });
        return menu;
    }
    juce::PopupMenu effectMenu(Id track, int index) {
        juce::PopupMenu menu;
        for (const auto& type : deviceTypes())
            if (type.kind == DeviceType::Kind::effect)
                menu.addItem(juce::PopupMenu::Item(type.name).setImage(icons::create(Icon::effect, theme())).setAction([this, track, index, id = type.id] { addEffect(track, id, {}, index); }));
        const auto plugins = shell.plugins(false);
        if (! plugins.empty())
            menu.addSeparator();
        for (const auto& p : plugins)
            menu.addItem(juce::PopupMenu::Item(p.name).setImage(icons::create(Icon::plugin, theme())).setAction([this, track, index, p] { addEffect(track, p.id, p.name, index); }));
        return menu;
    }

private:
    void rebuild() {
        strips.clear();
        for (const auto& t : session.project().mixer) {
            strips.push_back(std::make_unique<Strip>(*this, t.id));
            list.addAndMakeVisible(*strips.back());
        }
        layoutStrips();
        refresh();
    }
    void refresh() {
        for (auto& s : strips)
            s->refresh();
        rack.refresh();
        rack.fit(rackView);
    }
    void layoutStrips() {
        const int width = (int) strips.size() * stripWidth + 44;
        const int h = view.getHeight() - (width > view.getWidth() ? view.getScrollBarThickness() : 0);
        int x = 2;
        for (auto& s : strips) {
            s->setBounds(x, 0, stripWidth, h);
            x += stripWidth + (x == 2 ? 6 : 0); // the master stands apart
        }
        add.setBounds(x + 4, h / 2 - 13, 26, 26);
        list.setSize(juce::jmax(width, view.getWidth()), h);
    }

    juce::Component list;
    juce::Viewport view;
    std::vector<std::unique_ptr<Strip>> strips;
    ToolButton add { "Add mixer track", Icon::plus, "Add a mixer track" };
    EffectRack rack;
    juce::Viewport rackView;
};

// ---- Strip ----

Strip::Strip(Desk& d, Id trackId) : id(trackId), desk(d) {
    light.setComponentID("trackMute" + juce::String(id)); // for automated tests
    pan.setComponentID("trackPan" + juce::String(id));
    fader.setComponentID("trackVolume" + juce::String(id));
    light.onMute = [this](bool on) { set("mute", on); };
    light.onSolo = [this](bool on) { set("solo", on); };
    pan.setTooltip("Panning");
    fader.setTooltip("Volume");
    pan.onChange = [this](float v, const juce::String& key) { set("pan", v, key); };
    fader.onChange = [this](float v, const juce::String& key) { set("volume", v, key); };
    pan.onMenu = [this](juce::PopupMenu& m) { m.addSeparator(); m.addItem("Create automation clip", [this] { desk.mainShell().automate(id, "pan"); }); };
    fader.onMenu = [this](juce::PopupMenu& m) { m.addSeparator(); m.addItem("Create automation clip", [this] { desk.mainShell().automate(id, "volume"); }); };
    for (auto* c : std::initializer_list<juce::Component*> { &light, &pan, &meter, &fader })
        addAndMakeVisible(*c);
}

const MixerTrack* Strip::track() const { return desk.current().project().findMixerTrack(id); }

void Strip::set(const char* name, const juce::var& value, const juce::String& key) {
    desk.current().run("mixer.set", makeArgs({ { "track", id }, { name, value } }), key);
}

void Strip::refresh() {
    if (const auto* t = track()) {
        light.set(t->mute, t->solo);
        pan.setValue(t->pan);
        fader.setValue(t->volume);
        repaint();
    }
}

void Strip::frame() {
    // The top bar already takes the master's peaks, so its meter here reads the same values from it
    if (auto* state = desk.current().audioEngine().trackState(id)) {
        if (id == desk.current().project().master().id)
            meter.push(state->shownLeft, state->shownRight);
        else
            meter.push(state->left.take(), state->right.take());
    }
}

void Strip::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    const auto* m = track();
    if (m == nullptr)
        return;
    const auto r = getLocalBounds().toFloat().reduced(1.0f, 1.0f);
    const bool selected = desk.current().currentMixerTrack() == id;
    const float radius = t.aero ? 3.0f : t.radius;
    if (t.aero) {
        const auto base = selected ? t.select : t.toolbar;
        g.setGradientFill(juce::ColourGradient::vertical(base.top, r.getY(), base.lowerMiddle, r.getBottom()));
    } else {
        g.setColour(selected ? t.surface.interpolatedWith(t.accentBright, 0.18f) : t.surface);
    }
    g.fillRoundedRectangle(r, radius);
    g.setColour(selected ? t.selectLine : t.line);
    g.drawRoundedRectangle(r.reduced(0.5f), radius, selected ? 1.6f : 1.0f);

    const auto header = r.withHeight(19.0f).reduced(2.0f, 2.0f);
    paint::block(g, header, juce::Colour(m->colour), t, false, 2.0f);
    g.setFont(Theme::font(11.0f, id == desk.current().project().master().id));
    g.setColour(paint::textOn(juce::Colour(m->colour)));
    g.drawFittedText(m->name, header.reduced(3.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.75f);

    g.setFont(Theme::font(10.5f));
    g.setColour(m->mute ? t.textFaint : t.text);
    g.drawText(formatDb(m->volume), getLocalBounds().removeFromBottom(18), juce::Justification::centred);
    for (int i = 0; i < juce::jmin(maxEffects, (int) m->effects.size()); ++i) // one dot per effect
        paint::led(g, { 5.0f + (float) i * 5.7f, (float) getHeight() - 23.0f, 5.5f, 5.5f }, t.accentBright, m->effects[(size_t) i].enabled, t);
    if (dropping) {
        g.setColour(t.accentBright);
        g.drawRoundedRectangle(r, radius, 2.0f);
    }
}

void Strip::resized() {
    auto r = getLocalBounds().reduced(5, 0).withTrimmedTop(21).withTrimmedBottom(25);
    auto top = r.removeFromTop(28);
    pan.setBounds(top.removeFromLeft(30).withSizeKeepingCentre(26, 26));
    light.setBounds(top.withSizeKeepingCentre(20, 20));
    r.removeFromTop(2);
    fader.setBounds(r.removeFromLeft(30));
    r.removeFromLeft(4);
    meter.setBounds(r.removeFromLeft(18).reduced(0, 6));
}

void Strip::mouseDown(const juce::MouseEvent& e) {
    desk.current().selectMixerTrack(id);
    if (e.mods.isPopupMenu())
        showMenu();
}

void Strip::mouseDoubleClick(const juce::MouseEvent& e) { if (e.y < 21) rename(); }

void Strip::rename() {
    askForText(*this, "Track name", track()->name, [this](const juce::String& n) { if (n.trim().isNotEmpty()) set("name", n.trim()); });
}

void Strip::showMenu() {
    const auto& p = desk.current().project();
    const auto* m = track();
    const bool master = id == p.master().id;
    juce::PopupMenu menu;
    menu.addSectionHeader(m->name);
    menu.addItem("Rename...", [this] { rename(); });
    menu.addSubMenu("Colour", colourMenu(m->colour, [this](juce::uint32 c) { set("colour", colourToText(c)); }));
    menu.addSubMenu("Add effect", desk.effectMenu(id, -1), (int) m->effects.size() < maxEffects);
    menu.addSeparator();
    const int index = (int) (m - p.mixer.data());
    const auto move = [this](int to) { desk.current().run("mixer.move", makeArgs({ { "track", id }, { "index", to } })); };
    menu.addItem("Move left", index > 1, false, [move, index] { move(index - 1); });
    menu.addItem("Move right", ! master && index + 1 < (int) p.mixer.size(), false, [move, index] { move(index + 1); });
    menu.addSeparator();
    menu.addItem("Delete track", ! master, false, [this] { desk.current().run("mixer.remove", makeArgs({ { "track", id } })); });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(*this).withMousePosition());
}

bool Strip::isInterestedInDragSource(const SourceDetails& d) {
    const auto item = DragItem::from(d);
    return item && (item->type == DragItem::Type::effect || item->type == DragItem::Type::device);
}

void Strip::itemDropped(const SourceDetails& d) {
    dropping = false;
    repaint();
    const auto item = DragItem::from(d);
    if (item->type == DragItem::Type::device) {
        const bool copy = juce::ModifierKeys::currentModifiers.isCtrlDown();
        if (copy || findById(track()->effects, item->id) == nullptr)
            desk.placeEffect(item->id, id, -1, copy);
        return;
    }
    desk.current().selectMixerTrack(id);
    desk.addEffect(id, item->value, item->label);
}

// ---- Effect rack ----

EffectRack::EffectRack(Desk& d) : desk(d) {
    setComponentID("effectRack"); // for automated tests
    output.setTooltip("Where this track sends its sound");
    output.setWantsKeyboardFocus(false);
    output.onChange = [this] { if (output.getSelectedId() > 0) desk.current().run("mixer.set", makeArgs({ { "track", desk.current().currentMixerTrack() }, { "output", output.getSelectedId() } })); };
    addAndMakeVisible(output);
    addSend.onClick = [this] { showSendMenu(); };
    addAndMakeVisible(addSend);
    setTooltip("Click a name to edit the effect, its light to bypass it, right click for more. Drag it to another place or track; Ctrl copies");
}

const MixerTrack* EffectRack::track() const { return desk.current().project().findMixerTrack(desk.current().currentMixerTrack()); }

void EffectRack::refresh() {
    const auto& p = desk.current().project();
    const auto* t = track();
    output.clear(juce::dontSendNotification);
    if (t != nullptr) {
        const bool master = t->id == p.master().id;
        for (const auto& m : p.mixer)
            if (m.id != t->id && ! edit::createsFeedback(p, t->id, m.id))
                output.addItem("To " + m.name, m.id);
        output.setEnabled(! master);
        output.setTextWhenNothingSelected(master ? "To the audio device" : "");
        if (! master)
            output.setSelectedId(t->output != 0 ? t->output : p.master().id, juce::dontSendNotification);
    }
    // Rows are kept while the targets stay the same, so that a drag is not interrupted
    const auto& wanted = t != nullptr ? t->sends : std::vector<Send> {};
    const auto source = t != nullptr ? t->id : 0;
    if (source != shownTrack || ! std::equal(wanted.begin(), wanted.end(), sends.begin(), sends.end(), [](const Send& a, const SendRow& b) { return a.target == b.target; })) {
        shownTrack = source;
        sends.clear();
        for (const auto& s : wanted) {
            auto amount = std::make_unique<ValueControl>(ValueControl::Style::slider, volumeSpec());
            amount->setTooltip("How much of this track goes there. Right click to remove");
            amount->onChange = [this, source, target = s.target](float v, const juce::String& key) { desk.current().run("mixer.send", makeArgs({ { "track", source }, { "target", target }, { "amount", v } }), key); };
            amount->onMenu = [this, source, target = s.target](juce::PopupMenu& m) {
                m.addSeparator();
                m.addItem("Create automation clip", [this, source, target] { desk.mainShell().automate(source, sendParam(target)); });
                m.addItem("Remove send", [this, source, target] { desk.current().run("mixer.send", makeArgs({ { "track", source }, { "target", target }, { "remove", true } })); });
            };
            addAndMakeVisible(*amount);
            sends.push_back({ s.target, {}, std::move(amount) });
        }
        layoutSends();
    }
    for (size_t i = 0; i < sends.size(); ++i) {
        const auto* target = p.findMixerTrack(sends[i].target);
        sends[i].name = target != nullptr ? target->name : juce::String();
        sends[i].amount->setValue(t->sends[i].amount);
    }
    addSend.setVisible(t != nullptr && t->id != p.master().id);
    repaint();
}

int EffectRack::neededHeight() const {
    const auto* t = track();
    const int effects = t != nullptr ? juce::jmin(maxEffects, (int) t->effects.size() + 1) : 1;
    const bool master = t == nullptr || t->id == desk.current().project().master().id;
    return 58 + effects * slotHeight + 6 + (int) sends.size() * slotHeight + (master ? 0 : 26);
}

void EffectRack::resized() {
    output.setBounds(5, 29, getWidth() - 10, 23);
    layoutSends();
}

void EffectRack::layoutSends() {
    const auto* t = track();
    const bool master = t == nullptr || t->id == desk.current().project().master().id;
    sendsTop = getHeight() - (int) sends.size() * slotHeight - (master ? 0 : 26);
    for (size_t i = 0; i < sends.size(); ++i)
        sends[i].amount->setBounds(getWidth() / 2, sendsTop + (int) i * slotHeight, getWidth() / 2 - 8, slotHeight - 2);
    addSend.setBounds(5, getHeight() - 25, 110, 22);
}

void EffectRack::showSendMenu() {
    const auto& p = desk.current().project();
    const auto* t = track();
    juce::PopupMenu menu;
    for (const auto& m : p.mixer)
        if (m.id != t->id && m.id != p.master().id && ! edit::createsFeedback(p, t->id, m.id) && std::none_of(t->sends.begin(), t->sends.end(), [&](const Send& s) { return s.target == m.id; }))
            menu.addItem(m.name, [this, from = t->id, to = m.id] { desk.current().run("mixer.send", makeArgs({ { "track", from }, { "target", to } })); });
    if (menu.getNumItems() == 0)
        menu.addItem("There is no other track to send to", false, false, nullptr);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(addSend));
}

void EffectRack::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    g.fillAll(t.surface);
    paint::toolbar(g, getLocalBounds().withHeight(26), t);
    g.setColour(t.frameLine);
    g.fillRect(0, 0, 1, getHeight());
    const auto* m = track();
    if (m == nullptr)
        return;
    g.setFont(Theme::font(12.0f, true));
    g.setColour(t.text);
    g.drawText("Effects: " + m->name, getLocalBounds().withHeight(26).withTrimmedLeft(9), juce::Justification::centredLeft);
    if (sendsTop < getHeight()) {
        g.setColour(t.line);
        g.fillRect(5, sendsTop - 4, getWidth() - 10, 1);
        g.setFont(Theme::font(12.0f));
        g.setColour(t.text);
        for (size_t i = 0; i < sends.size(); ++i)
            g.drawText("To " + sends[i].name, 9, sendsTop + (int) i * slotHeight, getWidth() / 2 - 12, slotHeight - 2, juce::Justification::centredLeft);
    }
    for (int i = 0; i < maxEffects; ++i) {
        const auto r = slotBounds(i).toFloat();
        if (r.getBottom() > (float) sendsTop - 4.0f)
            break;
        if (i < (int) m->effects.size()) {
            const auto& e = m->effects[(size_t) i];
            paint::button(g, r, t, i == hovered ? paint::ButtonState::hover : paint::ButtonState::normal);
            paint::led(g, juce::Rectangle<float>(11.0f, 11.0f).withCentre({ r.getX() + 12.0f, r.getCentreY() }), juce::Colour(0xff4fd04a), e.enabled, t);
            g.setFont(Theme::font(12.0f));
            g.setColour(e.enabled ? t.text : t.textFaint);
            g.drawText(e.displayName(), r.withTrimmedLeft(24.0f).withTrimmedRight(6.0f), juce::Justification::centredLeft);
        } else {
            g.setColour(t.line.withMultipliedAlpha(i == hovered ? 2.2f : 1.0f));
            g.drawRoundedRectangle(r.reduced(0.5f), t.radiusSmall, 1.0f);
            if (i == (int) m->effects.size()) {
                g.setFont(Theme::font(11.5f));
                g.setColour(i == hovered ? t.accent : t.textMuted);
                g.drawText("Add effect...", r.withTrimmedLeft(24.0f), juce::Justification::centredLeft);
                icons::draw(g, Icon::plus, juce::Rectangle<float>(12.0f, 12.0f).withCentre({ r.getX() + 12.0f, r.getCentreY() }), t);
            }
        }
    }
}

void EffectRack::mouseDown(const juce::MouseEvent& e) {
    const auto* m = track();
    const int i = slotAt(e.getPosition());
    if (m == nullptr || i < 0)
        return;
    auto& s = desk.current();
    const auto at = juce::PopupMenu::Options().withTargetComponent(this).withMousePosition();
    if (i >= (int) m->effects.size()) {
        desk.effectMenu(m->id, -1).showMenuAsync(at);
        return;
    }
    const auto effect = m->effects[(size_t) i];
    const auto toggle = [&s, effect] { s.run("device.set", makeArgs({ { "device", effect.id }, { "enabled", ! effect.enabled } })); };
    if (! e.mods.isPopupMenu()) {
        if (e.x < slotBounds(i).getX() + 22)
            toggle();
        else
            pressed = effect.id;
        return;
    }
    juce::PopupMenu menu;
    menu.addSectionHeader(effect.displayName());
    menu.addItem("Edit", [this, effect] { desk.mainShell().editDevice(effect.id); });
    menu.addItem(effect.enabled ? "Bypass" : "Turn on", toggle);
    if (effect.isPlugin())
        if (auto parameters = pluginParameterMenu(desk.mainShell(), effect.id); parameters.getNumItems() > 0)
            menu.addSubMenu("Automate", parameters);
    menu.addSubMenu("Insert before", desk.effectMenu(m->id, i), (int) m->effects.size() < maxEffects);
    menu.addItem("Move up", i > 0, false, [&s, effect, i] { s.run("effect.move", makeArgs({ { "device", effect.id }, { "index", i - 1 } })); });
    menu.addItem("Move down", i + 1 < (int) m->effects.size(), false, [&s, effect, i] { s.run("effect.move", makeArgs({ { "device", effect.id }, { "index", i + 1 } })); });
    const bool full = (int) m->effects.size() >= maxEffects;
    menu.addItem("Duplicate", ! full, false, [this, effect, i, track = m->id] { desk.placeEffect(effect.id, track, i + 1, true); });
    menu.addSubMenu("Move to", desk.trackMenu(m->id, [this, effect](Id to) { desk.placeEffect(effect.id, to, -1, false); }));
    menu.addSubMenu("Copy to", desk.trackMenu(m->id, [this, effect](Id to) { desk.placeEffect(effect.id, to, -1, true); }));
    menu.addSeparator();
    menu.addItem("Remove", [&s, effect] { s.run("effect.remove", makeArgs({ { "device", effect.id } })); });
    menu.showMenuAsync(at);
}

void EffectRack::mouseDrag(const juce::MouseEvent& e) {
    auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this);
    if (pressed == 0 || container == nullptr || container->isDragAndDropActive() || e.getDistanceFromDragStart() < 5)
        return;
    const auto slot = slotBounds(slotAt(e.getMouseDownPosition()));
    const auto offset = slot.getPosition() - e.getMouseDownPosition();
    container->startDragging(DragItem { DragItem::Type::device, {}, std::exchange(pressed, 0) }.toVar(), this, juce::ScaledImage(createComponentSnapshot(slot)), false, &offset);
}

void EffectRack::mouseUp(const juce::MouseEvent&) {
    if (const auto effect = std::exchange(pressed, 0); effect != 0)
        desk.mainShell().editDevice(effect);
}

bool EffectRack::isInterestedInDragSource(const SourceDetails& d) {
    const auto item = DragItem::from(d);
    return item && (item->type == DragItem::Type::effect || item->type == DragItem::Type::device);
}

void EffectRack::itemDropped(const SourceDetails& d) {
    setHovered(-1);
    const auto item = DragItem::from(d);
    const auto* m = track();
    if (m == nullptr)
        return;
    const int slot = slotAt(d.localPosition.toInt()), index = slot < (int) m->effects.size() ? slot : -1;
    if (item->type == DragItem::Type::device)
        desk.placeEffect(item->id, m->id, index, juce::ModifierKeys::currentModifiers.isCtrlDown());
    else
        desk.addEffect(m->id, item->value, item->label, index);
}

} // namespace

std::unique_ptr<Panel> createMixer(Shell& s) { return std::make_unique<Desk>(s); }

} // namespace sonarium
