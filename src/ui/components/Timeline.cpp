#include "ui/components/Timeline.h"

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
    setTooltip(song ? "Click to move the playhead; drag with the right button to mark a loop" : "Click to move the playhead");
}

void Ruler::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    paint::toolbar(g, getLocalBounds(), t);
    const auto& p = session.project();
    const auto clip = g.getClipBounds();
    if (song && p.loopEnd > p.loopStart) {
        const auto r = juce::Rectangle<float>::leftTopRightBottom(axis.x(p.loopStart), 1.0f, axis.x(p.loopEnd), (float) getHeight() - 1.0f);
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
        g.fillRect(x, (float) getHeight() * 0.45f, 1.0f, (float) getHeight());
        g.setColour(t.textMuted);
        g.drawText(juce::String(i + 1), juce::Rectangle<float>(x + 3.0f, 0.0f, 40.0f, (float) getHeight()), juce::Justification::centredLeft);
        if (every == 1 && ticksPerBeat * axis.pixelsPerTick > 30.0) {
            g.setColour(t.textFaint);
            for (int beat = 1; beat < p.beatsPerBar; ++beat) {
                const float bx = axis.x((double) (i * bar + beat * ticksPerBeat));
                g.fillRect(bx, (float) getHeight() * 0.7f, 1.0f, (float) getHeight());
            }
        }
    }
}

int Ruler::gridTick(float x) const { return snapTick(axis.tick(x), axis.automaticGrid(session.project().ticksPerBar())); }

void Ruler::mouseDown(const juce::MouseEvent& e) {
    markingLoop = song && (e.mods.isPopupMenu() || e.mods.isCtrlDown());
    loopAnchor = gridTick(e.position.x);
    gesture = session.newGesture();
    if (! markingLoop)
        mouseDrag(e);
}

void Ruler::mouseDrag(const juce::MouseEvent& e) {
    const int tick = gridTick(e.position.x);
    if (! markingLoop) {
        if (onSeek)
            onSeek(tick);
        return;
    }
    if (tick != loopAnchor)
        session.run("project.set", makeArgs({ { "loopEnabled", true }, { "loopStart", juce::jmin(tick, loopAnchor) }, { "loopEnd", juce::jmax(tick, loopAnchor) } }), gesture);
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
