#include "ui/layouts/TopBar.h"

#include "ui/components/TapTempo.h"

namespace sonarium {

using juce::Rectangle;

OrbButton::OrbButton(const juce::String& name, Icon i, juce::Colour c, const juce::String& tooltip) : ButtonWithMenu(name), icon(i), tint(c) {
    setTooltip(tooltip);
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
}

bool OrbButton::hitTest(int x, int y) {
    const auto r = getLocalBounds().toFloat();
    return juce::Point<float>((float) x, (float) y).getDistanceFrom(r.getCentre()) <= juce::jmin(r.getWidth(), r.getHeight()) * 0.5f;
}

void OrbButton::paintButton(juce::Graphics& g, bool over, bool down) {
    const auto& t = Theme::of(*this);
    auto r = getLocalBounds().toFloat();
    const float size = juce::jmin(r.getWidth(), r.getHeight()) - 3.0f;
    r = r.withSizeKeepingCentre(size, size);
    const bool lit = getToggleState();
    auto body = lit ? tint : tint.withMultipliedSaturation(t.dark ? 0.75f : 0.85f);
    if (over)
        body = body.brighter(0.18f);
    if ((lit || over) && ! t.black) {
        juce::ColourGradient glow(tint.withAlpha(lit ? 0.75f : 0.4f), r.getCentre(), tint.withAlpha(0.0f), r.getCentre().translated(size * 0.62f, 0.0f), true);
        glow.addColour(0.75, tint.withAlpha(lit ? 0.6f : 0.3f));
        g.setGradientFill(glow);
        g.fillEllipse(r.expanded(1.5f));
    }
    if (t.black) { // a plain disc; the symbol has the colour until it is on
        g.setColour(lit ? tint : (over ? t.buttonHover : t.button).top);
        g.fillEllipse(r);
        g.setColour(lit ? tint : t.buttonLine);
        g.drawEllipse(r.reduced(0.5f), 1.0f);
    } else if (! t.aero) { // softer bubble
        g.setGradientFill(juce::ColourGradient::vertical(body.brighter(0.55f), r.getY(), body.darker(0.08f), r.getBottom()));
        g.fillEllipse(r);
        g.setColour(juce::Colours::white.withAlpha(0.5f));
        g.drawEllipse(r.reduced(0.8f), 1.0f);
    } else {
        g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::white, r.getY(), body.darker(0.7f), r.getBottom())); // chrome rim
        g.fillEllipse(r);
        const auto inner = r.reduced(1.8f);
        juce::ColourGradient fill(body.darker(0.45f), inner.getCentreX(), inner.getY(), body.brighter(0.75f), inner.getCentreX(), inner.getBottom(), false);
        fill.addColour(0.5, body.darker(0.1f));
        g.setGradientFill(fill);
        g.fillEllipse(inner);
        g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::white.withAlpha(0.85f), inner.getY(), juce::Colours::white.withAlpha(0.18f), inner.getCentreY()));
        g.fillEllipse(inner.reduced(size * 0.10f, size * 0.03f).withHeight(inner.getHeight() * 0.48f));
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.drawEllipse(r, 1.0f);
    }
    if (down) {
        g.setColour(juce::Colours::black.withAlpha(0.18f));
        g.fillEllipse(r);
    }
    // White symbols: they must read on the coloured glass in every theme
    juce::Path symbol;
    const auto c = r.getCentre();
    const float s = size * 0.2f;
    if (icon == Icon::play)
        symbol.addTriangle(c.x - s * 0.75f, c.y - s * 1.1f, c.x - s * 0.75f, c.y + s * 1.1f, c.x + s * 1.2f, c.y);
    else if (icon == Icon::pause) {
        symbol.addRectangle(c.x - s * 0.95f, c.y - s, s * 0.65f, s * 2.0f);
        symbol.addRectangle(c.x + s * 0.3f, c.y - s, s * 0.65f, s * 2.0f);
    } else if (icon == Icon::record)
        symbol.addEllipse(c.x - s, c.y - s, s * 2.0f, s * 2.0f);
    else
        symbol.addRectangle(c.x - s * 0.85f, c.y - s * 0.85f, s * 1.7f, s * 1.7f);
    if (t.black) {
        g.setColour(lit ? juce::Colours::white : tint.brighter(0.2f));
        g.fillPath(symbol);
        return;
    }
    g.setColour(juce::Colours::black.withAlpha(0.4f));
    g.fillPath(symbol, juce::AffineTransform::translation(0.0f, 1.0f));
    g.setColour(icon == Icon::record && lit ? juce::Colour(0xffffe3dd) : juce::Colours::white);
    g.fillPath(symbol);
}

void TopBar::Hint::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    g.setFont(Theme::font(11.5f));
    g.setColour(t.textMuted);
    g.drawFittedText(text, getLocalBounds().reduced(8, 0), juce::Justification::centredLeft, 2, 0.9f);
}

void TopBar::ModeSwitch::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    auto r = getLocalBounds();
    const auto draw = [&](Rectangle<int> area, const char* text, bool on, juce::Colour colour) {
        paint::button(g, area.toFloat(), t, on ? paint::ButtonState::on : isMouseOver() ? paint::ButtonState::hover : paint::ButtonState::normal);
        paint::led(g, Rectangle<float>(8.0f, 8.0f).withCentre({ (float) area.getX() + 9.0f, (float) area.getCentreY() }), colour, on, t);
        g.setFont(Theme::font(11.0f, true));
        g.setColour(on ? t.text : t.textMuted);
        g.drawText(text, area.withTrimmedLeft(15).withTrimmedRight(3), juce::Justification::centredLeft);
    };
    draw(r.removeFromTop(r.getHeight() / 2), "PAT", ! bar.session.songMode(), t.warning);
    draw(r, "SONG", bar.session.songMode(), t.leaf);
}

void TopBar::Display::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    auto r = getLocalBounds();
    paint::lcd(g, r.toFloat(), t);
    g.setColour(t.lcdText);
    g.setFont(Theme::font(19.0f, true));
    g.drawText(text, r.withTrimmedBottom(12).withTrimmedTop(2), juce::Justification::centred);
    g.setColour(t.lcdDim);
    g.setFont(Theme::font(9.5f));
    g.drawText(showTime ? "MIN : SEC : CS" : "BAR : BEAT : TICK", r.removeFromBottom(15), juce::Justification::centred);
}

juce::PopupMenu historyMenu(Session& session) {
    constexpr int most = 20;
    juce::PopupMenu menu;
    const auto redo = session.projectStore().redoLabels(most), undo = session.projectStore().undoLabels(most);
    for (int i = redo.size(); --i >= 0;)
        menu.addItem("Redo: " + redo[i], [&session, i] { session.redo(i + 1); });
    menu.addItem("Now", false, true, nullptr);
    for (int i = 0; i < undo.size(); ++i)
        menu.addItem("Undo: " + undo[i], [&session, i] { session.undo(i + 1); });
    return menu;
}

TopBar::TopBar(Shell& s, juce::MenuBarModel& model) : Panel(s), menu(&model) {
    setName("Transport");
    const auto add = [this](juce::Component& c) { addAndMakeVisible(c); };
    for (auto* c : std::initializer_list<juce::Component*> { &menu, &hint, &mode, &play, &stop, &record, &metronome, &loop, &typing, &tempo, &display, &pattern,
                                                             &previousPattern, &nextPattern, &addPattern, &undo, &redo, &save, &master, &meter, &load })
        add(*c);
    hint.setInterceptsMouseClicks(false, false);

    const auto runs = [this](juce::Button& b, int id) { b.onClick = [this, id] { shell.commands().invokeDirectly(id, true); }; };
    runs(play, app::playPause);
    runs(stop, app::stop);
    runs(record, app::record);
    record.onMenu = [this] {
        juce::PopupMenu choices;
        for (const int id : std::initializer_list<int> { app::recordNotes, app::recordAudio, app::recordControls, 0, app::countIn })
            if (id == 0)
                choices.addSeparator();
            else
                choices.addCommandItem(&shell.commands(), id);
        choices.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(record));
    };
    runs(metronome, app::metronome);
    runs(loop, app::loop);
    runs(typing, app::typingKeyboard);
    runs(previousPattern, app::previousPattern);
    runs(nextPattern, app::nextPattern);
    runs(addPattern, app::addPattern);
    runs(undo, app::undo);
    runs(redo, app::redo);
    for (auto* button : { &undo, &redo })
        button->onMenu = [this, button] { historyMenu(session).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(button)); };
    runs(save, app::save);

    pattern.setWantsKeyboardFocus(false);
    pattern.setTooltip("The pattern being edited. Click to choose, rename or remove");
    pattern.onClick = [this] { showPatternMenu(); };

    tempo.setTooltip("Tempo: drag, or double click to type. Right click to tap it");
    tempo.formatter = [](float v) { return juce::String(v, 1); };
    tempo.onChange = [this](float v, const juce::String& key) { session.run("project.set", makeArgs({ { "bpm", std::round(v * 100.0f) / 100.0f } }), key); };
    tempo.onMenu = [this](juce::PopupMenu& m) {
        m.addSeparator();
        m.addItem("Tap tempo...", [this] { showTapTempo(tempo, [this](double bpm) { session.run("project.set", makeArgs({ { "bpm", bpm } }), "tapTempo"); }); });
        shell.addControlItems(m, 0, "bpm");
    };
    master.onMenu = [this](juce::PopupMenu& m) { shell.addControlItems(m, session.project().master().id, "volume"); };
    master.setTooltip("Master volume");
    master.onChange = [this](float v, const juce::String& key) { session.run("mixer.set", makeArgs({ { "track", session.project().master().id }, { "volume", v } }), key); };
    load.setFont(Theme::font(10.0f));
    load.setJustificationType(juce::Justification::centredRight);
    load.setInterceptsMouseClicks(false, false);

    const std::tuple<PanelType, Icon, const char*, int> buttons[] = {
        { PanelType::playlist, Icon::playlist, "Playlist (F5)", app::showPlaylist },
        { PanelType::channelRack, Icon::channelRack, "Channel rack (F6)", app::showChannelRack },
        { PanelType::pianoRoll, Icon::pianoRoll, "Piano roll (F7)", app::showPianoRoll },
        { PanelType::browser, Icon::browser, "Browser (F8)", app::showBrowser },
        { PanelType::mixer, Icon::mixer, "Mixer (F9)", app::showMixer },
        { PanelType::vocals, Icon::microphone, "Vocals (F3)", app::showVocals },
    };
    for (const auto& [type, icon, tip, id] : buttons) {
        auto b = std::make_unique<ToolButton>(tip, icon, tip);
        runs(*b, id);
        add(*b);
        panels[type] = std::move(b);
    }
    setHint("Welcome to Sonarium");
    refresh();
}

void TopBar::setHint(const juce::String& text) {
    if (hint.text != text) {
        hint.text = text;
        hint.repaint();
    }
}

void TopBar::setPanelVisible(PanelType type, bool visible) { panels[type]->setToggleState(visible, juce::dontSendNotification); }

void TopBar::refresh() {
    const auto& p = session.project();
    play.setIcon(session.isPlaying() ? Icon::pause : Icon::play);
    play.setToggleState(session.isPlaying(), juce::dontSendNotification);
    record.setToggleState(session.isRecordArmed(), juce::dontSendNotification);
    metronome.setToggleState(session.metronome(), juce::dontSendNotification);
    loop.setToggleState(p.loopEnabled, juce::dontSendNotification);
    tempo.setValue((float) p.bpm);
    master.setValue(p.master().volume);
    if (const auto* current = p.findPattern(session.currentPattern()))
        pattern.setButtonText(current->name);
    undo.setEnabled(session.projectStore().undoLabel().isNotEmpty());
    redo.setEnabled(session.projectStore().redoLabel().isNotEmpty());
    undo.setTooltip(undo.isEnabled() ? "Undo: " + session.projectStore().undoLabel() + " (Ctrl+Z). Right click for all steps" : "Nothing to undo");
    redo.setTooltip(redo.isEnabled() ? "Redo: " + session.projectStore().redoLabel() + " (Ctrl+Y). Right click for all steps" : "Nothing to redo");
    mode.repaint();
}

juce::String TopBar::positionText(double tick) const {
    if (! display.showTime)
        return formatPosition(tick, session.project().beatsPerBar);
    const double seconds = tick / ticksPerBeat * 60.0 / juce::jmax(1.0, session.audioEngine().currentTempo());
    const int cs = (int) (seconds * 100.0);
    return juce::String(cs / 6000) + ":" + juce::String(cs / 100 % 60).paddedLeft('0', 2) + ":" + juce::String(cs % 100).paddedLeft('0', 2);
}

void TopBar::frame() {
    const auto text = positionText(session.position());
    if (text != display.text) {
        display.text = text;
        display.repaint();
    }
    if (auto* state = session.audioEngine().trackState(session.project().master().id)) {
        state->shownLeft = state->left.take();
        state->shownRight = state->right.take();
        meter.push(state->shownLeft, state->shownRight);
    }
    if (++frameCount % 30 == 0) {
        auto& devices = session.audio().devices();
        const bool running = session.audio().isRunning();
        load.setText(running ? "CPU " + juce::String(juce::roundToInt(devices.getCpuUsage() * 100.0)) + "%" : "No audio", juce::dontSendNotification);
        load.setColour(juce::Label::textColourId, running ? theme().textMuted : theme().danger);
        typing.setToggleState(session.preferences().values().getBoolValue("typingKeyboard", false), juce::dontSendNotification);
    }
}

void TopBar::showPatternMenu() {
    const auto& p = session.project();
    juce::PopupMenu menuItems;
    for (const auto& item : p.patterns) {
        auto swatch = std::make_unique<juce::DrawableRectangle>();
        swatch->setRectangle(Rectangle<float>(16.0f, 16.0f));
        swatch->setFill(juce::Colour(item.colour));
        menuItems.addItem(juce::PopupMenu::Item(item.name).setTicked(item.id == session.currentPattern()).setImage(std::move(swatch)).setAction([this, id = item.id] {
            session.selectPattern(id);
        }));
    }
    menuItems.addSeparator();
    menuItems.addItem("Rename...", [this] {
        const auto* current = session.project().findPattern(session.currentPattern());
        askForText(pattern, "Pattern name", current->name, [this, id = current->id](const juce::String& name) {
            if (name.trim().isNotEmpty())
                session.run("pattern.set", makeArgs({ { "pattern", id }, { "name", name.trim() } }));
        });
    });
    const auto* current = p.findPattern(session.currentPattern());
    menuItems.addSubMenu("Colour", colourMenu(current->colour, [this, id = current->id](juce::uint32 c) {
        session.run("pattern.set", makeArgs({ { "pattern", id }, { "colour", colourToText(c) } }));
    }));
    menuItems.addCommandItem(&shell.commands(), app::duplicatePattern);
    menuItems.addCommandItem(&shell.commands(), app::removePattern);
    menuItems.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(pattern));
}

void TopBar::paint(juce::Graphics& g) {
    const auto& t = theme();
    shell.backdrop().paintGlass(g, getLocalBounds(), shell.component().getLocalPoint(this, juce::Point<int>()));
    const auto r = getLocalBounds().toFloat();
    if (t.aero) {
        auto gloss = t.toolbar;
        for (auto* c : { &gloss.top, &gloss.upperMiddle, &gloss.lowerMiddle, &gloss.bottom })
            *c = c->withAlpha(0.86f);
        g.setGradientFill(gloss.gradient(r));
    } else {
        g.setGradientFill(juce::ColourGradient::vertical(t.glassStrong.withMultipliedAlpha(0.95f), 0.0f, t.glass, r.getBottom()));
    }
    g.fillRect(r);
    g.setColour(t.glassEdge);
    g.fillRect(r.withHeight(1.0f));
    g.setColour(t.frameLine.withMultipliedAlpha(0.7f));
    g.fillRect(r.withTop(r.getBottom() - 1.0f));
    g.setColour(t.line);
    for (int x : { menu.getRight() + 4, typing.getRight() + 6, addPattern.getRight() + 6 })
        g.fillRect(x, 8, 1, getHeight() - 16);
}

void TopBar::resized() {
    auto r = getLocalBounds().reduced(4, 4);
    // In a narrow window, what the menus offer as well gives way first
    const bool showSwitches = getWidth() >= 1220, showHistory = getWidth() >= 1320;
    for (auto* c : std::initializer_list<juce::Component*> { &metronome, &loop, &typing })
        c->setVisible(showSwitches);
    for (auto* c : std::initializer_list<juce::Component*> { &save, &redo, &undo })
        c->setVisible(showHistory);
    auto left = r.removeFromLeft(getWidth() >= 1375 ? 292 : 244);
    menu.setBounds(left.removeFromTop(24));
    hint.setBounds(left);
    r.removeFromLeft(12);
    const auto middle = [&](juce::Component& c, int w, int h) { c.setBounds(r.removeFromLeft(w).withSizeKeepingCentre(w, h)); r.removeFromLeft(3); };
    middle(mode, 58, 46);
    middle(play, 48, 48);
    middle(stop, 36, 36);
    middle(record, 36, 36);
    r.removeFromLeft(3);
    if (showSwitches) {
        middle(metronome, 27, 27);
        middle(loop, 27, 27);
        middle(typing, 27, 27);
        r.removeFromLeft(7);
    }
    r.removeFromLeft(3);
    middle(tempo, 66, 34);
    middle(display, 132, 44);
    r.removeFromLeft(4);
    auto arrows = r.removeFromLeft(18).withSizeKeepingCentre(18, 38);
    previousPattern.setBounds(arrows.removeFromTop(19));
    nextPattern.setBounds(arrows);
    middle(pattern, juce::jlimit(70, 130, r.getWidth() - (showHistory ? 506 : 400)), 28);
    middle(addPattern, 27, 27);

    auto masterArea = r.removeFromRight(130);
    master.setBounds(masterArea.removeFromLeft(38).withSizeKeepingCentre(38, 38));
    masterArea.removeFromLeft(6);
    masterArea = masterArea.withSizeKeepingCentre(masterArea.getWidth(), 38);
    meter.setBounds(masterArea.removeFromTop(18));
    load.setBounds(masterArea);
    r.removeFromRight(8);
    if (showHistory) {
        for (auto* b : { &save, &redo, &undo })
            b->setBounds(r.removeFromRight(30).withSizeKeepingCentre(28, 28));
        r.removeFromRight(8);
    }
    r.removeFromLeft(6);
    const int each = juce::jmin(36, r.getWidth() / 6);
    for (auto type : { PanelType::playlist, PanelType::channelRack, PanelType::pianoRoll, PanelType::browser, PanelType::mixer, PanelType::vocals }) {
        panels[type]->setBounds(r.removeFromLeft(each).withSizeKeepingCentre(each - 2, 34));
    }
}

} // namespace sonarium
