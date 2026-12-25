#include "ui/components/Timeline.h"

#include "ui/components/Controls.h"

namespace sonarium {

int TimeAxis::automaticGrid(int ticksPerBar) const {
    for (int grid : { ticksPerStep / 4, ticksPerStep / 2, ticksPerStep, ticksPerBeat / 2, ticksPerBeat, ticksPerBar })
        if (grid * pixelsPerTick >= 9.0)
            return grid;
    return ticksPerBar;
}

int snapTick(double tick, int grid) { return juce::jmax(0, grid <= 1 ? juce::roundToInt(tick) : juce::roundToInt(tick / grid) * grid); }
int snapTickDown(double tick, int grid) { return juce::jmax(0, grid <= 1 ? (int) tick : (int) std::floor(tick / grid) * grid); }

static const std::pair<const char*, int> snapChoices[] = {
    { "Automatic", -1 }, { "None", 1 }, { "1/4 step", ticksPerStep / 4 }, { "1/3 step", ticksPerStep / 3 }, { "1/2 step", ticksPerStep / 2 }, { "Step", ticksPerStep },
    { "1/3 beat", ticksPerBeat / 3 }, { "1/2 beat", ticksPerBeat / 2 }, { "Beat", ticksPerBeat }, { "Bar", 0 },
};

SnapBox::SnapBox(Session& s, const juce::String& preferenceKey) : session(s), key(preferenceKey) {
    int id = 1;
    for (const auto& [name, ticks] : snapChoices)
        addItem(juce::String("Snap: ") + name, id++);
    setSelectedId(s.preferences().values().getIntValue(key, 1), juce::dontSendNotification);
    setTooltip("The grid for adding, moving and resizing. Hold Alt to ignore it");
    setWantsKeyboardFocus(false);
    onChange = [this] { session.preferences().values().setValue(key, getSelectedId()); };
}

int SnapBox::grid(const TimeAxis& axis, const juce::ModifierKeys& mods) const {
    if (mods.isAltDown())
        return 1;
    const int bar = session.project().ticksPerBar(), ticks = snapChoices[(size_t) juce::jlimit(1, (int) std::size(snapChoices), getSelectedId()) - 1].second;
    return ticks < 0 ? axis.automaticGrid(bar) : ticks == 0 ? bar : ticks;
}

void paintTimeGrid(juce::Graphics& g, juce::Rectangle<int> area, const TimeAxis& axis, int beatsPerBar, const Theme& t, bool shadeBars) {
    const auto clip = g.getClipBounds().getIntersection(area);
    if (clip.isEmpty())
        return;
    const int bar = beatsPerBar * ticksPerBeat;
    const auto lines = [&](int spacing, juce::Colour colour, int skip) {
        if (spacing * axis.pixelsPerTick < 5.0)
            return;
        g.setColour(colour);
        for (auto i = (juce::int64) std::floor(axis.tick((float) (clip.getX() - area.getX())) / spacing); ; ++i) {
            const int x = area.getX() + (int) axis.x((double) (i * spacing));
            if (x >= clip.getRight())
                break;
            if (i >= 0 && (skip == 0 || (i * spacing) % skip != 0))
                g.fillRect(x, clip.getY(), 1, clip.getHeight());
        }
    };
    if (shadeBars) {
        const int group = bar * axis.pixelsPerTick < 40.0 ? bar * 4 : bar;
        g.setColour(t.gridShade.withAlpha(t.dark ? 0.55f : 0.7f));
        for (auto i = (juce::int64) std::floor(axis.tick((float) (clip.getX() - area.getX())) / group); ; ++i) {
            const float x = (float) area.getX() + axis.x((double) (i * group));
            if (x >= (float) clip.getRight())
                break;
            if (i % 2 != 0)
                g.fillRect(juce::Rectangle<float>(x, (float) clip.getY(), (float) (group * axis.pixelsPerTick), (float) clip.getHeight()).toNearestIntEdges());
        }
    }
    lines(ticksPerStep, t.gridStep, ticksPerBeat);
    lines(ticksPerBeat, t.gridBeat, bar);
    lines(bar * axis.pixelsPerTick < 12.0 ? bar * 4 : bar, t.gridBar, 0);
}

// ---- Ruler ----

Ruler::Ruler(Session& s, TimeAxis& a, bool isSong) : session(s), axis(a), song(isSong) {
    setTooltip(song ? "Click to move the playhead. Right button: drag to mark a loop, click to add a marker" : "Click to move the playhead");
}

juce::Rectangle<float> Ruler::boundsOf(const Marker& m) const {
    const float width = juce::GlyphArrangement::getStringWidth(Theme::font(10.0f), m.name) + 12.0f;
    return { axis.x(m.tick), 1.0f, width, (float) markerRow - 1.0f };
}

const Marker* Ruler::markerAt(juce::Point<float> p) const {
    const Marker* found = nullptr;
    if (song)
        for (const auto& m : session.project().markers) // the later ones are drawn on top
            if (boundsOf(m).contains(p))
                found = &m;
    return found;
}

void Ruler::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    paint::toolbar(g, getLocalBounds(), t);
    const auto& p = session.project();
    const auto clip = g.getClipBounds();
    const float top = hasMarkers() ? (float) markerRow : 0.0f, height = (float) getHeight() - top;
    if (song && p.loopEnd > p.loopStart) {
        const auto r = juce::Rectangle<float>::leftTopRightBottom(axis.x(p.loopStart), top + 1.0f, axis.x(p.loopEnd), (float) getHeight() - 1.0f);
        g.setColour((p.loopEnabled ? t.leaf : t.textFaint).withAlpha(0.4f));
        g.fillRect(r);
        g.setColour(p.loopEnabled ? t.leaf : t.textFaint);
        g.fillRect(r.withWidth(2.0f));
        g.fillRect(r.withLeft(r.getRight() - 2.0f));
    }
    const int bar = p.ticksPerBar();
    int every = 1;
    while (bar * every * axis.pixelsPerTick < 34.0)
        every *= 2;
    g.setFont(Theme::font(10.5f));
    for (auto i = (juce::int64) (juce::jmax(0.0, axis.tick((float) clip.getX() - 40.0f)) / bar) / every * every; ; i += every) {
        const float x = axis.x((double) (i * bar));
        if (x > (float) clip.getRight())
            break;
        g.setColour(t.gridBar);
        g.fillRect(x, top + height * 0.45f, 1.0f, height);
        g.setColour(t.textMuted);
        g.drawText(juce::String(i + 1), juce::Rectangle<float>(x + 3.0f, top, 40.0f, height), juce::Justification::centredLeft);
        if (every == 1 && ticksPerBeat * axis.pixelsPerTick > 30.0) {
            g.setColour(t.textFaint);
            for (int beat = 1; beat < p.beatsPerBar; ++beat) {
                const float bx = axis.x((double) (i * bar + beat * ticksPerBeat));
                g.fillRect(bx, top + height * 0.7f, 1.0f, height);
            }
        }
    }
    if (hasMarkers()) {
        g.setFont(Theme::font(10.0f));
        for (const auto& m : p.markers) {
            const auto r = boundsOf(m);
            g.setColour(t.accent);
            g.fillRect(r.getX(), 0.0f, 1.2f, (float) getHeight());
            paint::block(g, r, t.accent, t, false, 2.0f);
            g.setColour(paint::textOn(t.accent));
            g.drawText(m.name, r, juce::Justification::centred);
        }
    }
}

int Ruler::gridTick(float x) const { return snapTick(axis.tick(x), axis.automaticGrid(session.project().ticksPerBar())); }

void Ruler::mouseDown(const juce::MouseEvent& e) {
    markingLoop = song && (e.mods.isPopupMenu() || e.mods.isCtrlDown());
    loopAnchor = gridTick(e.position.x);
    gesture = session.newGesture();
    dragged = 0;
    if (markingLoop)
        return;
    if (const auto* marker = markerAt(e.position)) { // go exactly there; dragging moves it
        dragged = marker->id;
        if (onSeek)
            onSeek(marker->tick);
        return;
    }
    mouseDrag(e);
}

void Ruler::mouseDrag(const juce::MouseEvent& e) {
    const int tick = gridTick(e.position.x);
    if (dragged != 0) {
        if (e.mouseWasDraggedSinceMouseDown())
            session.run("marker.set", makeArgs({ { "marker", dragged }, { "tick", tick } }), gesture);
        return;
    }
    if (! markingLoop) {
        if (onSeek)
            onSeek(tick);
        return;
    }
    if (tick != loopAnchor)
        session.run("project.set", makeArgs({ { "loopEnabled", true }, { "loopStart", juce::jmin(tick, loopAnchor) }, { "loopEnd", juce::jmax(tick, loopAnchor) } }), gesture);
}

void Ruler::mouseUp(const juce::MouseEvent& e) {
    if (markingLoop && e.mods.isPopupMenu() && ! e.mouseWasDraggedSinceMouseDown())
        showMenu(e);
    markingLoop = false;
    dragged = 0;
}

void Ruler::showMenu(const juce::MouseEvent& e) {
    juce::PopupMenu menu;
    const auto rename = [this](Id id, const juce::String& name) {
        askForText(*this, "Marker name", name, [this, id](const juce::String& text) {
            if (text.trim().isNotEmpty())
                session.run("marker.set", makeArgs({ { "marker", id }, { "name", text.trim() } }));
        });
    };
    if (const auto* m = markerAt(e.position)) {
        menu.addSectionHeader(m->name);
        menu.addItem("Rename marker...", [rename, id = m->id, name = m->name] { rename(id, name); });
        menu.addItem("Delete marker", [this, id = m->id] { session.run("marker.remove", makeArgs({ { "marker", id } })); });
    } else {
        juce::PopupMenu names;
        for (const auto* name : { "Intro", "Verse", "Chorus", "Bridge", "Drop", "Outro" })
            names.addItem(name, [this, name, tick = gridTick(e.position.x)] { session.run("marker.add", makeArgs({ { "tick", tick }, { "name", name } })); });
        names.addSeparator();
        names.addItem("Other...", [this, tick = gridTick(e.position.x)] {
            askForText(*this, "Marker name", {}, [this, tick](const juce::String& text) {
                if (text.trim().isNotEmpty())
                    session.run("marker.add", makeArgs({ { "tick", tick }, { "name", text.trim() } }));
            });
        });
        menu.addSubMenu("Add marker", names);
    }
    const auto& p = session.project();
    if (p.loopEnd > p.loopStart) {
        menu.addSeparator();
        menu.addItem("Loop region", true, p.loopEnabled, [this, on = p.loopEnabled] { session.run("project.set", makeArgs({ { "loopEnabled", ! on } })); });
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
}

// ---- Playhead ----

void Playhead::place(float x, int height) {
    if (std::abs(x - exact) >= 0.25f || height != getHeight()) {
        exact = x;
        const auto target = juce::Rectangle<int>((int) std::floor(x) - 2, 0, 5, height);
        if (target != getBounds())
            setBounds(target);
        else
            repaint();
    }
}

void Playhead::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    const float x = exact - (float) getX();
    g.setColour(t.playhead.withAlpha(0.25f));
    g.fillRect(x - 1.5f, 0.0f, 4.0f, (float) getHeight());
    g.setColour(t.playhead);
    g.fillRect(x, 0.0f, 1.3f, (float) getHeight());
}

// ---- Positions ----

int patternLength(const Project& p, Id id) {
    const auto* pattern = p.findPattern(id);
    return pattern != nullptr ? pattern->lengthInTicks(p.beatsPerBar) : p.ticksPerBar();
}

std::optional<double> patternPosition(const Session& s) {
    const double position = s.position();
    if (! s.songMode())
        return position;
    const auto& p = s.project();
    for (const auto& clip : *p.clips)
        if (clip.kind == ClipKind::pattern && clip.source == s.currentPattern() && position >= clip.start && position < clip.end())
            return std::fmod(position - clip.start + clip.offset, patternLength(p, clip.source));
    return {};
}

bool followPlayhead(Session& s, TimeAxis& axis, double tick, int width) {
    if (! s.isPlaying() || width <= 0 || juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown() || ! s.preferences().values().getBoolValue("followPlayback", true))
        return false;
    const float x = axis.x(tick);
    if (x >= 0.0f && x <= (float) width * 0.96f)
        return false;
    axis.first = juce::jmax(0.0, tick - axis.visible(width) * 0.04);
    return true;
}

} // namespace sonarium
