#include "modules/Panels.h"
#include "core/Scales.h"
#include "project/MidiFiles.h"
#include "ui/components/Controls.h"
#include "ui/components/Timeline.h"

#include <set>

namespace sonarium {
namespace {

constexpr int keysWidth = 62, rulerHeight = 20, laneHeight = 74;

class Roll : public Panel, private juce::ScrollBar::Listener {
public:
    explicit Roll(Shell&);
    ~Roll() override { stopAudition(); }

    juce::String panelTitle() const override {
        const auto* c = channel();
        const auto* p = pattern();
        return "Piano roll" + (c != nullptr && p != nullptr ? " - " + c->name + " (" + p->name + ")" : juce::String());
    }
    void projectChanged(const Project&, const Project&) override;
    void projectClosing() override { // copied notes fit into any project
        selection.clear();
        shownChannel = shownPattern = 0;
    }
    void selectionChanged() override;
    void frame() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool canEdit(EditAction) const override;
    void edit(EditAction) override;
    bool keyPressed(const juce::KeyPress&) override;
    void lookAndFeelChanged() override { resized(); }

private:
    struct Keys;
    struct Grid;
    struct Lane;
    enum class Tool { draw, select };

    const Channel* channel() const { return session.project().findChannel(session.currentChannel()); }
    const Pattern* pattern() const { return session.project().findPattern(session.currentPattern()); }
    const NoteList& notes() const;
    std::vector<Note> selectedNotes() const;

    int rowOf(int key) const { return 127 - key; }
    float yOf(int key) const { return (float) (rowOf(key) * keyHeight) - scrollY; }
    int keyAt(float y) const { return juce::jlimit(0, 127, 127 - (int) std::floor((y + scrollY) / (float) keyHeight)); }

    juce::Result addNotes(const std::vector<Note>&, const juce::String& gesture, bool select);
    void setNotes(const std::vector<Note>&, const juce::String& gesture);
    void removeNotes(const std::vector<Id>&, const juce::String& gesture = {});
    /** Applies a change to the selected notes, or to all if none are selected. */
    void transform(const std::function<void(std::vector<Note>&)>&);

    void audition(int key, float velocity);
    void stopAudition();
    void showTools();
    /** Shows the scale of the song; a song without one leaves the choice as it was last made. */
    void followScale();
    void apply(const juce::String& action, float amount = 0.5f);
    void updateScrollBars();
    void axisChanged();
    void centreOnNotes();
    void scrollBarMoved(juce::ScrollBar*, double) override;
    void wheel(const juce::MouseEvent&, const juce::MouseWheelDetails&);
    const NamedIntervals& scale() const { return scaleTypes()[(size_t) juce::jlimit(0, (int) scaleTypes().size() - 1, scaleBox.getSelectedId() - 1)]; }
    int root() const { return juce::jmax(0, rootBox.getSelectedId() - 1); }

    TimeAxis axis { 0.075, 0.0 };
    int keyHeight = 15;
    float scrollY = 0.0f;
    std::set<Id> selection;
    int lastLength = ticksPerStep * 4;
    float lastVelocity = 0.8f;
    std::vector<Note> clipboard;
    std::map<int, Id> auditioned; // key to channel
    Id shownChannel = 0, shownPattern = 0;
    Tool tool = Tool::draw;

    ToolButton drawTool { "Draw", Icon::pencil, "Draw: click to add, drag to move, drag the right edge to resize, right button deletes (P)" };
    ToolButton selectTool { "Select", Icon::select, "Select: drag a frame around notes (E). Ctrl does the same with the draw tool" };
    ToolButton toolsButton { "Tools", Icon::settings, "Quantize, transpose, legato, MIDI files and more", true };
    SnapBox snap;
    juce::ComboBox chordBox, rootBox, scaleBox;
    juce::ToggleButton lockScale { "Lock" };
    juce::ToggleButton ghosts { "Ghosts" };
    std::unique_ptr<Keys> keys;
    std::unique_ptr<Grid> grid;
    std::unique_ptr<Lane> lane;
    Ruler ruler;
    juce::ScrollBar horizontal { false }, vertical { true };
    std::unique_ptr<juce::FileChooser> chooser;
};

// ---- Keyboard ----

struct Roll::Keys : juce::Component {
    explicit Keys(Roll& r) : roll(r) { setTitle("Keyboard"); setOpaque(true); }
    void paint(juce::Graphics& g) override {
        const auto& t = Theme::of(*this);
        const float w = (float) getWidth(), h = (float) roll.keyHeight;
        const auto clip = g.getClipBounds();
        g.fillAll(t.keyWhite);
        for (int key = roll.keyAt((float) clip.getBottom()); key <= roll.keyAt((float) clip.getY()); ++key) {
            const float y = roll.yOf(key);
            const bool sounding = roll.auditioned.count(key) > 0;
            if (isBlackKey(key)) {
                const juce::Rectangle<float> r(0.0f, y, w * 0.62f, h);
                g.setGradientFill(juce::ColourGradient::horizontal(t.keyBlack.brighter(0.25f), 0.0f, t.keyBlack.darker(0.35f), r.getRight()));
                g.fillRect(r.reduced(0.0f, 0.5f));
                g.setColour(juce::Colours::white.withAlpha(0.25f));
                g.fillRect(0.0f, y + 1.0f, r.getWidth() - 2.0f, 1.0f);
            } else {
                g.setGradientFill(juce::ColourGradient::horizontal(t.keyWhite.darker(0.10f), 0.0f, t.keyWhite, w * 0.4f));
                g.fillRect(0.0f, y, w, h);
                if (key % 12 == 0 || key % 12 == 5) {
                    g.setColour(t.gridBar.withAlpha(0.8f));
                    g.fillRect(0.0f, y + h - 1.0f, w, 1.0f);
                }
            }
            if (sounding) {
                g.setColour(t.accentBright.withAlpha(0.65f));
                g.fillRect(0.0f, y, isBlackKey(key) ? w * 0.62f : w, h);
            }
            const bool named = key % 12 == 0 || roll.keyHeight >= 14;
            if (named && ! isBlackKey(key)) {
                g.setFont(Theme::font(juce::jmin(11.0f, h * 0.72f), key % 12 == 0));
                g.setColour(juce::Colour(0xff274057).withAlpha(key % 12 == 0 ? 1.0f : 0.45f));
                g.drawText(keyName(key), juce::Rectangle<float>(0.0f, y, w - 4.0f, h), juce::Justification::centredRight);
            }
        }
        g.setColour(t.frameLine);
        g.fillRect(getWidth() - 1, 0, 1, getHeight());
    }
    void mouseDown(const juce::MouseEvent& e) override { play(e); }
    void mouseDrag(const juce::MouseEvent& e) override { play(e); }
    void mouseUp(const juce::MouseEvent&) override { roll.stopAudition(); repaint(); }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { roll.wheel(e, w); }
    void play(const juce::MouseEvent& e) {
        const int key = roll.keyAt(e.position.y);
        if (roll.auditioned.count(key) == 0) {
            roll.stopAudition();
            roll.audition(key, juce::jlimit(0.3f, 1.0f, e.position.x / (float) getWidth()));
            repaint();
        }
    }
    Roll& roll;
};

// ---- Notes ----

struct Roll::Grid : juce::Component {
    explicit Grid(Roll& r) : roll(r) {
        setOpaque(true);
        addAndMakeVisible(playhead);
        setTitle("Notes");
    }

    juce::Rectangle<float> boundsOf(const Note& n) const {
        return juce::Rectangle<float>::leftTopRightBottom(roll.axis.x(n.start), roll.yOf(n.key), juce::jmax(roll.axis.x(n.start) + 3.0f, roll.axis.x(n.end())), roll.yOf(n.key) + (float) roll.keyHeight);
    }
    const Note* noteAt(juce::Point<float> p) const {
        const auto& list = roll.notes();
        for (auto it = list.rbegin(); it != list.rend(); ++it)
            if (boundsOf(*it).contains(p))
                return &*it;
        return nullptr;
    }
    bool onEdge(const Note& n, juce::Point<float> p) const {
        const auto r = boundsOf(n);
        return p.x > r.getRight() - juce::jmin(7.0f, r.getWidth() * 0.35f);
    }

    void paint(juce::Graphics& g) override {
        const auto& t = Theme::of(*this);
        const auto clip = g.getClipBounds();
        g.fillAll(t.gridBack);
        const bool useScale = roll.scaleBox.getSelectedId() > 1;
        for (int key = roll.keyAt((float) clip.getBottom()); key <= roll.keyAt((float) clip.getY()); ++key) {
            const float y = roll.yOf(key), h = (float) roll.keyHeight;
            const bool shaded = useScale ? ! isInScale(key, roll.root(), roll.scale()) : isBlackKey(key);
            if (shaded) {
                g.setColour(t.gridShade.darker(useScale ? 0.10f : 0.03f));
                g.fillRect((float) clip.getX(), y, (float) clip.getWidth(), h);
            } else if (useScale && (key - roll.root()) % 12 == 0) {
                g.setColour(t.accentSoft);
                g.fillRect((float) clip.getX(), y, (float) clip.getWidth(), h);
            }
            g.setColour(key % 12 == 0 ? t.gridBeat : t.gridStep.withMultipliedAlpha(0.8f));
            g.fillRect((float) clip.getX(), y + h - 1.0f, (float) clip.getWidth(), 1.0f);
        }
        const auto& project = roll.session.project();
        paintTimeGrid(g, getLocalBounds(), roll.axis, project.beatsPerBar, t, false);
        const auto* pattern = roll.pattern();
        const auto* channel = roll.channel();
        if (pattern == nullptr || channel == nullptr)
            return;

        if (roll.ghosts.getToggleState()) {
            for (const auto& c : project.channels)
                if (c.id != channel->id)
                    for (const auto& n : pattern->notesFor(c.id)) {
                        const auto r = boundsOf(n);
                        if (r.getSmallestIntegerContainer().intersects(clip)) {
                            g.setColour(juce::Colour(c.colour).withAlpha(0.22f));
                            g.fillRoundedRectangle(r.reduced(0.5f), 2.0f);
                        }
                    }
        }
        const auto colour = juce::Colour(channel->colour);
        for (const auto& n : pattern->notesFor(channel->id)) {
            const auto r = boundsOf(n);
            if (! r.getSmallestIntegerContainer().expanded(1).intersects(clip))
                continue;
            const auto shade = colour.interpolatedWith(t.gridBack, (1.0f - n.velocity) * 0.5f);
            paint::block(g, r, shade, t, roll.selection.count(n.id) > 0);
            if (r.getWidth() > 26.0f && r.getHeight() >= 11.0f) {
                g.setFont(Theme::font(juce::jmin(10.5f, r.getHeight() - 2.0f)));
                g.setColour(paint::textOn(shade).withAlpha(0.85f));
                g.drawText(keyName(n.key), r.reduced(4.0f, 0.0f), juce::Justification::centredLeft, false);
            }
        }
        const float end = roll.axis.x(patternLength(project, pattern->id));
        if (end < (float) getWidth()) { // beyond the loop
            g.setColour(juce::Colours::black.withAlpha(t.dark ? 0.35f : 0.08f));
            g.fillRect(getLocalBounds().toFloat().withLeft(end));
            g.setColour(t.accentBright);
            g.fillRect(end, 0.0f, 1.0f, (float) getHeight());
        }
        if (! marquee.isEmpty()) {
            g.setColour(t.accentBright.withAlpha(0.18f));
            g.fillRect(marquee);
            g.setColour(t.accentBright);
            g.drawRect(marquee, 1.0f);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override {
        const auto* n = noteAt(e.position);
        setMouseCursor(n == nullptr ? juce::MouseCursor::NormalCursor : onEdge(*n, e.position) ? juce::MouseCursor::RightEdgeResizeCursor : juce::MouseCursor::DraggingHandCursor);
        if (n == nullptr)
            roll.shell.setHint(keyName(roll.keyAt(e.position.y)) + "   " + formatPosition(roll.axis.tick(e.position.x), roll.session.project().beatsPerBar));
    }

    void mouseDown(const juce::MouseEvent& e) override {
        roll.grabKeyboardFocus();
        gesture = roll.session.newGesture();
        start = e.position;
        original.clear();
        drag = Drag::none;
        if (e.mods.isMiddleButtonDown()) {
            drag = Drag::pan;
            panFrom = { (float) roll.axis.first, roll.scrollY };
            return;
        }
        if (roll.channel() == nullptr)
            return;
        const auto* n = noteAt(e.position);
        if (e.mods.isPopupMenu()) {
            drag = Drag::erase;
            eraseAt(e.position);
            return;
        }
        if (n == nullptr && (roll.tool == Tool::select || e.mods.isCtrlDown())) {
            drag = Drag::marquee;
            kept = e.mods.isShiftDown() ? roll.selection : std::set<Id> {};
            roll.selection = kept;
            roll.repaint();
            return;
        }
        if (n != nullptr && e.mods.isCtrlDown()) {
            if (! roll.selection.erase(n->id))
                roll.selection.insert(n->id);
            roll.repaint();
            return;
        }
        if (n == nullptr) {
            const int step = roll.snap.grid(roll.axis, e.mods);
            const int at = snapTickDown(roll.axis.tick(e.position.x), step);
            int key = roll.keyAt(e.position.y);
            const bool locked = roll.lockScale.getToggleState() && roll.scaleBox.getSelectedId() > 1;
            if (locked)
                key = nearestInScale(key, roll.root(), roll.scale());
            std::vector<Note> chord;
            for (int interval : chordTypes()[(size_t) juce::jmax(0, roll.chordBox.getSelectedId() - 1)].intervals) {
                const int wanted = juce::jmin(127, key + interval), played = locked ? nearestInScale(wanted, roll.root(), roll.scale()) : wanted;
                if (key + interval <= 127 && std::none_of(chord.begin(), chord.end(), [&](const Note& x) { return x.key == played; })) // the scale can bring two together
                    chord.push_back({ 0, at, roll.lastLength, played, roll.lastVelocity });
            }
            roll.addNotes(chord, gesture, true);
            drag = Drag::move;
        } else {
            if (roll.selection.count(n->id) == 0)
                roll.selection = { n->id };
            roll.lastLength = n->length;
            roll.lastVelocity = n->velocity;
            drag = onEdge(*n, e.position) ? Drag::resize : Drag::move;
            if (e.mods.isShiftDown() && drag == Drag::move)
                roll.addNotes(roll.selectedNotes(), gesture, true); // copies stay selected and are dragged
        }
        original = roll.selectedNotes();
        roll.stopAudition();
        for (const auto& note : original)
            if (drag == Drag::move && original.size() <= 6)
                roll.audition(note.key, note.velocity);
        roll.repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        const auto delta = e.position - start;
        switch (drag) {
            case Drag::pan:
                roll.axis.first = juce::jmax(0.0, panFrom.x - delta.x / roll.axis.pixelsPerTick);
                roll.scrollY = panFrom.y - delta.y;
                roll.axisChanged();
                return;
            case Drag::erase: eraseAt(e.position); return;
            case Drag::marquee: {
                marquee = juce::Rectangle<float>(start, e.position);
                roll.selection = kept;
                for (const auto& n : roll.notes())
                    if (boundsOf(n).intersects(marquee))
                        roll.selection.insert(n.id);
                roll.repaint();
                return;
            }
            case Drag::none: return;
            default: break;
        }
        if (original.empty())
            return;
        const int step = roll.snap.grid(roll.axis, e.mods);
        auto changed = original;
        if (drag == Drag::move) {
            int earliest = original.front().start, low = 127, high = 0;
            for (const auto& n : original) {
                earliest = juce::jmin(earliest, n.start);
                low = juce::jmin(low, n.key);
                high = juce::jmax(high, n.key);
            }
            int ticks = juce::roundToInt(delta.x / roll.axis.pixelsPerTick);
            if (std::abs(delta.x) < 4.0f && ! moved)
                ticks = 0;
            else
                moved = true;
            if (step > 1)
                ticks = juce::roundToInt((double) ticks / step) * step;
            ticks = juce::jmax(ticks, -earliest);
            const int keyDelta = juce::jlimit(-low, 127 - high, roll.keyAt(e.position.y) - roll.keyAt(start.y));
            const bool locked = roll.lockScale.getToggleState() && roll.scaleBox.getSelectedId() > 1;
            for (auto& n : changed) {
                n.start += ticks;
                n.key = locked && keyDelta != 0 ? nearestInScale(n.key + keyDelta, roll.root(), roll.scale()) : n.key + keyDelta;
            }
            if (keyDelta != lastKeyDelta && original.size() <= 6) {
                roll.stopAudition();
                for (const auto& n : changed)
                    roll.audition(n.key, n.velocity);
            }
            lastKeyDelta = keyDelta;
        } else {
            for (auto& n : changed) {
                const int end = snapTick(n.end() + delta.x / roll.axis.pixelsPerTick, step);
                n.length = juce::jmax(step > 1 ? juce::jmin(step, n.length) : 10, end - n.start);
            }
            roll.lastLength = changed.front().length;
        }
        roll.setNotes(changed, gesture);
        const auto& first = changed.front();
        roll.shell.setHint(keyName(first.key) + "   " + formatPosition(first.start, roll.session.project().beatsPerBar) + "   " + juce::String((double) first.length / ticksPerStep, 2) + " steps");
    }

    void mouseUp(const juce::MouseEvent&) override {
        drag = Drag::none;
        moved = false;
        lastKeyDelta = 0;
        marquee = {};
        roll.stopAudition();
        roll.repaint();
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { roll.wheel(e, w); }

    void eraseAt(juce::Point<float> p) {
        if (const auto* n = noteAt(p))
            roll.removeNotes({ n->id }, gesture);
    }

    enum class Drag { none, move, resize, marquee, erase, pan };
    Roll& roll;
    Playhead playhead;
    Drag drag = Drag::none;
    juce::Point<float> start, panFrom;
    std::vector<Note> original;
    std::set<Id> kept;
    juce::Rectangle<float> marquee;
    juce::String gesture;
    bool moved = false;
    int lastKeyDelta = 0;
};

// ---- Velocities ----

struct Roll::Lane : juce::Component, juce::SettableTooltipClient {
    explicit Lane(Roll& r) : roll(r) { setOpaque(true); setTooltip("Velocity: drag up or down; draw across to shape several notes"); }
    float yOf(float velocity) const { return (float) getHeight() - 3.0f - velocity * (float) (getHeight() - 10); }
    void paint(juce::Graphics& g) override {
        const auto& t = Theme::of(*this);
        g.fillAll(t.gridShade);
        paintTimeGrid(g, getLocalBounds(), roll.axis, roll.session.project().beatsPerBar, t, false);
        g.setColour(t.gridBar);
        g.fillRect(0, 0, getWidth(), 1);
        const auto* c = roll.channel();
        if (c == nullptr)
            return;
        for (const auto& n : roll.notes()) {
            const float x = roll.axis.x(n.start), y = yOf(n.velocity);
            if (x < -12.0f || x > (float) getWidth())
                continue;
            const auto colour = roll.selection.count(n.id) > 0 ? t.playhead : juce::Colour(c->colour);
            g.setColour(colour.darker(0.15f));
            g.fillRect(x, y, 2.0f, (float) getHeight() - y);
            g.setGradientFill(juce::ColourGradient(colour.brighter(0.8f), x + 1.0f, y - 4.0f, colour.darker(0.2f), x + 1.0f, y + 4.0f, false));
            g.fillEllipse(x - 3.0f, y - 4.0f, 8.0f, 8.0f);
            g.setColour(colour.darker(0.7f));
            g.drawEllipse(x - 3.0f, y - 4.0f, 8.0f, 8.0f, 0.8f);
        }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        gesture = roll.session.newGesture();
        last = e.position;
        mouseDrag(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        const float velocity = juce::jlimit(0.01f, 1.0f, ((float) getHeight() - 3.0f - e.position.y) / (float) (getHeight() - 10));
        const auto range = juce::Range<float>::between(last.x, e.position.x).expanded(5.0f);
        std::vector<Note> changed;
        for (auto n : roll.notes())
            if (range.contains(roll.axis.x(n.start) + 1.0f) && (roll.selection.empty() || roll.selection.count(n.id) > 0)) {
                n.velocity = velocity;
                changed.push_back(n);
            }
        last = e.position;
        if (! changed.empty()) {
            roll.setNotes(changed, gesture);
            roll.lastVelocity = velocity;
            roll.shell.setHint("Velocity: " + juce::String(juce::roundToInt(velocity * 100.0f)) + "%");
        }
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { roll.wheel(e, w); }
    Roll& roll;
    juce::Point<float> last;
    juce::String gesture;
};

// ---- Panel ----

Roll::Roll(Shell& s) : Panel(s), snap(session, "pianoRollSnap"), ruler(session, axis, false) {
    setName("Piano roll");
    setOpaque(true); // what is behind is not drawn again for every step of the playhead
    setWantsKeyboardFocus(true);
    keys = std::make_unique<Keys>(*this);
    grid = std::make_unique<Grid>(*this);
    lane = std::make_unique<Lane>(*this);
    grid->setComponentID("pianoGrid"); // for automated tests
    lane->setComponentID("pianoVelocities");
    drawTool.onClick = [this] { tool = Tool::draw; drawTool.setToggleState(true, juce::dontSendNotification); selectTool.setToggleState(false, juce::dontSendNotification); };
    selectTool.onClick = [this] { tool = Tool::select; drawTool.setToggleState(false, juce::dontSendNotification); selectTool.setToggleState(true, juce::dontSendNotification); };
    drawTool.setToggleState(true, juce::dontSendNotification);
    toolsButton.onClick = [this] { showTools(); };

    int id = 1;
    for (const auto& c : chordTypes()) {
        chordBox.addItem(id == 1 ? juce::String("Chord: off") : juce::String("Chord: ") + c.name, id);
        ++id;
    }
    chordBox.setTooltip("What a click with the draw tool adds");
    id = 1;
    for (const auto& c : scaleTypes()) {
        scaleBox.addItem(id == 1 ? juce::String("Scale: off") : juce::String(c.name), id);
        ++id;
    }
    scaleBox.setTooltip("Highlights the keys of a scale");
    for (int k = 0; k < 12; ++k)
        rootBox.addItem(keyName(k).dropLastCharacters(1), k + 1);
    rootBox.setTooltip("Root key of the scale");
    chordBox.setSelectedId(1, juce::dontSendNotification);
    rootBox.setComponentID("pianoScaleRoot"); // for automated tests
    scaleBox.setComponentID("pianoScale");
    followScale();
    rootBox.onChange = scaleBox.onChange = [this] {
        session.preferences().values().setValue("scaleRoot", rootBox.getSelectedId());
        session.preferences().values().setValue("scale", scaleBox.getSelectedId());
        session.run("project.set", makeArgs({ { "key", keyName(root()).dropLastCharacters(1) }, { "scale", scale().name } }));
        followScale();
        grid->repaint();
    };
    lockScale.setTooltip("Keep new and moved notes inside the scale");
    ghosts.setTooltip("Show the notes of the other channels faintly");
    ghosts.setToggleState(true, juce::dontSendNotification);
    ghosts.onClick = [this] { grid->repaint(); };
    ruler.onSeek = [this](int tick) {
        session.setSongMode(false);
        session.seek(juce::jmin(tick, patternLength(session.project(), session.currentPattern()) - 1));
    };
    for (auto* b : { &horizontal, &vertical }) {
        b->setAutoHide(false);
        b->addListener(this);
    }
    for (auto* c : std::initializer_list<juce::Component*> { &drawTool, &selectTool, &toolsButton, &snap, &chordBox, &rootBox, &scaleBox, &lockScale, &ghosts, keys.get(), grid.get(), lane.get(), &ruler, &horizontal, &vertical })
        addAndMakeVisible(*c);
    for (auto* c : std::initializer_list<juce::Component*> { &chordBox, &rootBox, &scaleBox, &lockScale, &ghosts, &horizontal, &vertical })
        c->setWantsKeyboardFocus(false);
    shownChannel = session.currentChannel();
    shownPattern = session.currentPattern();
    setSize(900, 520);
    centreOnNotes();
}

const NoteList& Roll::notes() const {
    static const NoteList none;
    const auto* p = pattern();
    return p != nullptr ? p->notesFor(session.currentChannel()) : none;
}

std::vector<Note> Roll::selectedNotes() const {
    std::vector<Note> result;
    for (const auto& n : notes())
        if (selection.count(n.id) > 0)
            result.push_back(n);
    return result;
}

static juce::var noteArgs(const std::vector<Note>& list, bool withIds) {
    juce::Array<juce::var> array;
    for (const auto& n : list) {
        auto v = makeArgs({ { "start", n.start }, { "length", n.length }, { "key", n.key }, { "velocity", n.velocity } });
        if (withIds)
            v.getDynamicObject()->setProperty("id", n.id);
        array.add(v);
    }
    return array;
}

juce::Result Roll::addNotes(const std::vector<Note>& list, const juce::String& gesture, bool select) {
    if (list.empty())
        return juce::Result::ok();
    const auto result = session.run("notes.add", makeArgs({ { "pattern", session.currentPattern() }, { "channel", session.currentChannel() }, { "notes", noteArgs(list, false) } }), gesture);
    if (result.ok() && select) {
        selection.clear();
        if (const auto* ids = result.output["ids"].getArray())
            for (const auto& id : *ids)
                selection.insert((int) id);
    }
    return result.status;
}

void Roll::setNotes(const std::vector<Note>& list, const juce::String& gesture) {
    if (! list.empty())
        session.run("notes.set", makeArgs({ { "pattern", session.currentPattern() }, { "channel", session.currentChannel() }, { "notes", noteArgs(list, true) } }), gesture);
}

void Roll::removeNotes(const std::vector<Id>& ids, const juce::String& gesture) {
    if (! ids.empty())
        session.run("notes.remove", makeArgs({ { "pattern", session.currentPattern() }, { "channel", session.currentChannel() }, { "ids", makeIdList(ids) } }), gesture);
}

void Roll::transform(const std::function<void(std::vector<Note>&)>& change) {
    auto list = selection.empty() ? std::vector<Note>(notes().begin(), notes().end()) : selectedNotes();
    change(list);
    for (auto& n : list) {
        n.key = juce::jlimit(0, 127, n.key);
        n.start = juce::jmax(0, n.start);
        n.length = juce::jmax(1, n.length);
        n.velocity = juce::jlimit(0.01f, 1.0f, n.velocity);
    }
    setNotes(list, session.newGesture());
}

void Roll::apply(const juce::String& action, float amount) {
    auto args = makeArgs({ { "pattern", session.currentPattern() }, { "channel", session.currentChannel() }, { "action", action }, { "amount", amount },
                           { "grid", juce::jlimit(ticksPerStep / 4, ticksPerBeat, snap.grid(axis)) }, { "seed", juce::Random::getSystemRandom().nextInt(1 << 30) } });
    const bool some = ! selection.empty();
    if (some)
        args.getDynamicObject()->setProperty("ids", makeIdList({ selection.begin(), selection.end() }));
    const auto result = session.run("notes.transform", args);
    if (const auto* ids = result.output["ids"].getArray(); some && result.ok() && ids != nullptr) {
        selection.clear();
        for (const auto& id : *ids)
            selection.insert((int) id);
        repaint();
    }
}

void Roll::audition(int key, float velocity) {
    if (session.isPlaying() && session.isRecording())
        return;
    auditioned[key] = session.currentChannel();
    session.playNote(session.currentChannel(), key, velocity, true);
}

void Roll::stopAudition() {
    for (const auto& [key, id] : auditioned)
        session.playNote(id, key, 0.0f, false);
    if (! auditioned.empty())
        keys->repaint();
    auditioned.clear();
}

bool Roll::canEdit(EditAction a) const {
    switch (a) {
        case EditAction::paste: return ! clipboard.empty();
        case EditAction::selectAll:
        case EditAction::quantize: return ! notes().empty();
        default: return ! selection.empty();
    }
}

void Roll::edit(EditAction a) {
    const auto chosen = selectedNotes();
    const auto place = [&](std::vector<Note> list, int at) {
        int earliest = std::numeric_limits<int>::max();
        for (const auto& n : list)
            earliest = juce::jmin(earliest, n.start);
        for (auto& n : list)
            n.start += at - earliest;
        addNotes(list, session.newGesture(), true);
    };
    const auto barsEnd = [&](const std::vector<Note>& list) { // where a repeat of these notes starts
        int first = std::numeric_limits<int>::max(), last = 0;
        for (const auto& n : list) {
            first = juce::jmin(first, n.start);
            last = juce::jmax(last, n.end());
        }
        const int unit = last - first <= ticksPerBeat ? ticksPerBeat : session.project().ticksPerBar();
        return first + (last - first + unit - 1) / unit * unit;
    };
    switch (a) {
        case EditAction::cut:
        case EditAction::copy:
            if (chosen.empty())
                return;
            clipboard = chosen;
            if (a == EditAction::cut)
                removeNotes({ selection.begin(), selection.end() });
            break;
        case EditAction::paste: {
            if (clipboard.empty())
                return;
            const auto playing = patternPosition(session);
            place(clipboard, ! chosen.empty() ? barsEnd(chosen) : snapTickDown(playing.value_or(0.0), ticksPerBeat));
            break;
        }
        case EditAction::duplicate:
            if (! chosen.empty())
                place(chosen, barsEnd(chosen));
            break;
        case EditAction::remove: removeNotes({ selection.begin(), selection.end() }); break;
        case EditAction::selectAll:
            for (const auto& n : notes())
                selection.insert(n.id);
            repaint();
            break;
        case EditAction::quantize: {
            auto args = makeArgs({ { "pattern", session.currentPattern() }, { "channel", session.currentChannel() }, { "grid", juce::jmax(ticksPerStep / 4, snap.grid(axis)) } });
            if (! selection.empty())
                args.getDynamicObject()->setProperty("ids", makeIdList({ selection.begin(), selection.end() }));
            session.run("notes.quantize", args);
            break;
        }
    }
}

bool Roll::keyPressed(const juce::KeyPress& key) {
    const int code = key.getKeyCode();
    const auto mods = key.getModifiers();
    if (code == 'P' && ! mods.isAnyModifierKeyDown()) { drawTool.triggerClick(); return true; }
    if (code == 'E' && ! mods.isAnyModifierKeyDown()) { selectTool.triggerClick(); return true; }
    int keys_ = 0, ticks = 0;
    if (code == juce::KeyPress::upKey) keys_ = mods.isCtrlDown() ? 12 : 1;
    else if (code == juce::KeyPress::downKey) keys_ = mods.isCtrlDown() ? -12 : -1;
    else if (code == juce::KeyPress::leftKey) ticks = -snap.grid(axis);
    else if (code == juce::KeyPress::rightKey) ticks = snap.grid(axis);
    else return false;
    const auto chosen = selectedNotes();
    if (chosen.empty())
        return false;
    for (const auto& n : chosen) // the whole selection moves or nothing does
        if (n.key + keys_ < 0 || n.key + keys_ > 127 || n.start + ticks < 0)
            return true;
    transform([&](std::vector<Note>& list) { for (auto& n : list) { n.key += keys_; n.start += ticks; } });
    return true;
}

void Roll::showTools() {
    const auto& t = theme();
    juce::PopupMenu menu;
    menu.addSectionHeader(selection.empty() ? "All notes of the channel" : "Selected notes");
    const bool any = ! notes().empty();
    menu.addCommandItem(&shell.commands(), app::quantize, "Quantize to the grid", icons::create(Icon::magnet, t));
    menu.addItem("Quantize starts and lengths", any, false, [this] {
        auto args = makeArgs({ { "pattern", session.currentPattern() }, { "channel", session.currentChannel() }, { "grid", juce::jmax(ticksPerStep / 4, snap.grid(axis)) }, { "lengths", true } });
        if (! selection.empty())
            args.getDynamicObject()->setProperty("ids", makeIdList({ selection.begin(), selection.end() }));
        session.run("notes.quantize", args);
    });
    menu.addItem("Legato", any, false, [this] { apply("legato"); });
    menu.addItem("Chop into grid steps", any, false, [this] { apply("chop"); });
    menu.addItem("Arpeggiate chords", any, false, [this] { apply("arpeggiate"); });
    menu.addItem("Strum chords", any, false, [this] { apply("strum"); });
    menu.addItem("Reverse in time", any, false, [this] { apply("reverse"); });
    menu.addSeparator();
    menu.addItem("Octave up", any, false, [this] { transform([](auto& list) { for (auto& n : list) n.key += n.key + 12 <= 127 ? 12 : 0; }); });
    menu.addItem("Octave down", any, false, [this] { transform([](auto& list) { for (auto& n : list) n.key -= n.key >= 12 ? 12 : 0; }); });
    menu.addItem("Move into the scale", any && scaleBox.getSelectedId() > 1, false, [this] { transform([this](auto& list) { for (auto& n : list) n.key = nearestInScale(n.key, root(), scale()); }); });
    menu.addSeparator();
    menu.addItem("Humanize velocities", any, false, [this] { apply("humanizeVelocity", 0.25f); });
    menu.addItem("Humanize timing", any, false, [this] { apply("humanizeTiming", 0.25f); });
    menu.addItem("Reset velocities", any, false, [this] { transform([](auto& list) { for (auto& n : list) n.velocity = 0.8f; }); });
    menu.addSeparator();
    menu.addCommandItem(&shell.commands(), app::importMidi, "Import MIDI file...", icons::create(Icon::midiFile, t));
    menu.addItem("Export pattern as MIDI...", [this] {
        const auto* p = pattern();
        chooser = std::make_unique<juce::FileChooser>("Export the pattern as MIDI", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(juce::File::createLegalFileName(p->name) + ".mid"), "*.mid");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& c) {
            if (c.getResult() == juce::File() || pattern() == nullptr)
                return;
            const auto target = withExtension(c.getResult(), ".mid");
            const auto result = MidiFiles::writePattern(session.project(), *pattern(), target);
            session.post(result.failed() ? result.getErrorMessage() : "Wrote " + target.getFileName(), result.failed());
        });
    });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(toolsButton));
}

void Roll::followScale() {
    const auto& p = session.project();
    const auto* scale = findScale(p.scale);
    auto& values = session.preferences().values();
    rootBox.setSelectedId(scale != nullptr ? p.key + 1 : values.getIntValue("scaleRoot", 1), juce::dontSendNotification);
    scaleBox.setSelectedId(scale != nullptr ? (int) (scale - scaleTypes().data()) + 1 : values.getIntValue("scale", 1), juce::dontSendNotification);
    lockScale.setEnabled(scaleBox.getSelectedId() > 1);
}

void Roll::projectChanged(const Project& before, const Project& now) {
    if (before.key != now.key || before.scale != now.scale)
        followScale();
    std::set<Id> present;
    for (const auto& n : notes())
        if (selection.count(n.id) > 0)
            present.insert(n.id);
    selection = std::move(present);
    updateScrollBars();
    repaint();
}

void Roll::selectionChanged() {
    if (shownChannel == session.currentChannel() && shownPattern == session.currentPattern())
        return;
    stopAudition();
    shownChannel = session.currentChannel();
    shownPattern = session.currentPattern();
    selection.clear();
    if (! notes().empty())
        centreOnNotes();
    updateScrollBars();
    repaint();
}

void Roll::centreOnNotes() {
    int low = 127, high = 0;
    for (const auto& n : notes()) {
        low = juce::jmin(low, n.key);
        high = juce::jmax(high, n.key);
    }
    const float middle = high >= low ? (float) (low + high) * 0.5f : 63.0f;
    scrollY = (127.5f - middle) * (float) keyHeight - (float) grid->getHeight() * 0.5f;
    axis.first = 0.0;
    axisChanged();
}

void Roll::frame() {
    const auto position = patternPosition(session);
    if (position && followPlayhead(session, axis, *position, grid->getWidth()))
        axisChanged();
    grid->playhead.setVisible(position.has_value());
    if (position)
        grid->playhead.place(axis.x(*position), grid->getHeight());
}

void Roll::axisChanged() {
    const float limit = (float) (128 * keyHeight - grid->getHeight());
    scrollY = juce::jlimit(0.0f, juce::jmax(0.0f, limit), scrollY);
    updateScrollBars();
    repaint();
}

void Roll::updateScrollBars() {
    const double end = juce::jmax((double) patternLength(session.project(), session.currentPattern()) + session.project().ticksPerBar() * 2.0, axis.first + axis.visible(grid->getWidth()));
    horizontal.setRangeLimits(0.0, end, juce::dontSendNotification);
    horizontal.setCurrentRange(axis.first, axis.visible(grid->getWidth()), juce::dontSendNotification);
    horizontal.setSingleStepSize(ticksPerBeat);
    vertical.setRangeLimits(0.0, 128.0 * keyHeight, juce::dontSendNotification);
    vertical.setCurrentRange(scrollY, grid->getHeight(), juce::dontSendNotification);
    vertical.setSingleStepSize(keyHeight * 2);
}

void Roll::scrollBarMoved(juce::ScrollBar* bar, double start) {
    if (bar == &horizontal)
        axis.first = juce::jmax(0.0, start);
    else
        scrollY = (float) start;
    repaint();
}

void Roll::wheel(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const auto position = e.getEventRelativeTo(grid.get()).position;
    const float amount = w.isReversed ? -w.deltaY : w.deltaY;
    if (e.mods.isCtrlDown()) {
        axis.zoom(std::pow(1.6, amount * 2.0), juce::jmax(0.0f, position.x), 0.008, 1.2);
    } else if (e.mods.isAltDown()) {
        const float key = (position.y + scrollY) / (float) keyHeight;
        keyHeight = juce::jlimit(7, 30, keyHeight + (amount > 0.0f ? 1 : -1));
        scrollY = key * (float) keyHeight - position.y;
    } else if (e.mods.isShiftDown() || ! juce::approximatelyEqual(w.deltaX, 0.0f)) {
        axis.first = juce::jmax(0.0, axis.first - (juce::approximatelyEqual(w.deltaX, 0.0f) ? amount : -w.deltaX) * 260.0 / axis.pixelsPerTick);
    } else {
        scrollY -= amount * 220.0f;
    }
    axisChanged();
}

void Roll::paint(juce::Graphics& g) {
    const auto& t = theme();
    g.fillAll(t.surfaceSunken);
    paint::toolbar(g, getLocalBounds().withHeight(29), t);
    g.setColour(t.textMuted);
    g.setFont(Theme::font(10.5f));
    g.drawText("Velocity", juce::Rectangle<int>(4, lane->getY() + 4, keysWidth - 8, 14), juce::Justification::centredRight);
}

void Roll::resized() {
    auto r = getLocalBounds();
    auto bar = r.removeFromTop(29).reduced(4, 3);
    const auto place = [&](juce::Component& c, int w) { c.setBounds(bar.removeFromLeft(juce::jmin(w, bar.getWidth()))); bar.removeFromLeft(4); };
    place(drawTool, 24);
    place(selectTool, 24);
    place(toolsButton, toolsButton.idealWidth(23));
    place(snap, 124);
    place(chordBox, 124);
    place(rootBox, 50);
    place(scaleBox, 124);
    place(lockScale, 56);
    place(ghosts, 70);
    const int size = getLookAndFeel().getDefaultScrollbarWidth();
    auto bottom = r.removeFromBottom(size);
    vertical.setBounds(r.removeFromRight(size));
    horizontal.setBounds(bottom.withTrimmedLeft(keysWidth).withTrimmedRight(size));
    ruler.setBounds(r.removeFromTop(rulerHeight).withTrimmedLeft(keysWidth));
    lane->setBounds(r.removeFromBottom(juce::jmin(laneHeight, r.getHeight() / 3)).withTrimmedLeft(keysWidth));
    keys->setBounds(r.removeFromLeft(keysWidth));
    grid->setBounds(r);
    axisChanged();
}

} // namespace

std::unique_ptr<Panel> createPianoRoll(Shell& s) { return std::make_unique<Roll>(s); }

} // namespace sonarium
