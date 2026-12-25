#include "modules/Panels.h"
#include "modules/browser/Browser.h"
#include "modules/playlist/ClipSettings.h"
#include "project/FactoryContent.h"
#include "ui/components/Controls.h"
#include "ui/components/DragItem.h"
#include "ui/components/Timeline.h"

#include <set>

namespace sonarium {
namespace {

constexpr int pickerWidth = 128, headerWidth = 104, titleStrip = 14;

struct Source { ClipKind kind = ClipKind::pattern; Id id = 0; bool operator==(const Source&) const = default; };

class List : public Panel, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget, private juce::ScrollBar::Listener {
public:
    explicit List(Shell&);

    void projectChanged(const Project&, const Project&) override;
    void projectClosing() override {
        selection.clear();
        clipboard.clear();
        brush = {};
    }
    void selectionChanged() override;
    void samplesChanged() override { repaint(); }
    void frame() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override { resized(); }
    bool canEdit(EditAction) const override;
    void edit(EditAction) override;

    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragMove(const SourceDetails& d) override { dropPosition(d.localPosition.toFloat()); }
    void itemDragExit(const SourceDetails&) override { dropMark = {}; repaint(); }
    void itemDropped(const SourceDetails&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void fileDragMove(const juce::StringArray&, int x, int y) override { dropPosition({ (float) x, (float) y }); }
    void fileDragExit(const juce::StringArray&) override { dropMark = {}; repaint(); }
    void filesDropped(const juce::StringArray&, int x, int y) override;

private:
    struct Headers;
    struct Grid;
    struct Picker;
    enum class Tool { draw, select, slice, mute };

    const Project& project() const { return session.project(); }
    float yOf(int trackIndex) const { return (float) (trackIndex * trackHeight) - scrollY; }
    int trackIndexAt(float y) const { return (int) std::floor((y + scrollY) / (float) trackHeight); }
    int indexOfTrack(Id id) const {
        for (size_t i = 0; i < project().tracks.size(); ++i)
            if (project().tracks[i].id == id)
                return (int) i;
        return -1;
    }
    /** The natural length of a new clip. */
    int defaultLength(const Source&) const;
    double ticksPerSecond() const { return project().bpm / 60.0 * ticksPerBeat; }
    juce::String nameOf(const Source&) const;
    juce::Colour colourOf(const Clip&) const;

    std::vector<Clip> selectedClips() const;
    std::vector<Id> addClips(const std::vector<Clip>&, const juce::String& gesture);
    void setClips(const std::vector<Clip>&, const juce::String& gesture);
    void removeClips(const std::vector<Id>&, const juce::String& gesture = {});
    void dropPosition(juce::Point<float>);
    void dropSample(const juce::String& path, juce::Point<float>);
    void place(const Source&, juce::Point<float> inGrid);
    void showClipMenu(const Clip&, juce::Component& at);
    void showClipSettings(const Clip&);
    void showTrackMenu(const PlaylistTrack&, juce::Component& at);
    void renameTrack(const PlaylistTrack&, juce::Component& at);
    void makeUnique(const Clip&);
    void setTool(Tool);
    void updateScrollBars();
    void axisChanged();
    void scrollBarMoved(juce::ScrollBar*, double) override;
    void wheel(const juce::MouseEvent&, const juce::MouseWheelDetails&);
    void setBrush(const Source&);

    TimeAxis axis { 0.012, 0.0 };
    int trackHeight = 38;
    float scrollY = 0.0f;
    std::set<Id> selection;
    Source brush;
    Tool tool = Tool::draw;
    std::vector<Clip> clipboard;
    juce::Rectangle<float> dropMark;

    ToolButton drawTool { "Draw", Icon::pencil, "Draw: click to add the picked item, drag to move, drag the edges to resize, right button deletes" };
    ToolButton selectTool { "Select", Icon::select, "Select: drag a frame around clips. Ctrl does the same with the draw tool" };
    ToolButton sliceTool { "Slice", Icon::slice, "Slice: click a clip to cut it in two" };
    ToolButton muteTool { "Mute", Icon::mute, "Mute: click clips to silence them or bring them back" };
    SnapBox snap;
    std::unique_ptr<Picker> picker;
    std::unique_ptr<Headers> headers;
    std::unique_ptr<Grid> grid;
    Ruler ruler;
    juce::ScrollBar horizontal { false }, vertical { true };
    ToolButton addTrack { "Add track", Icon::plus, "Add a track", true };
};

// ---- What a click places ----

struct List::Picker : juce::Component {
    explicit Picker(List& l) : owner(l) {
        setOpaque(true);
        rows.owner = this;
        view.setViewedComponent(&rows, false);
        view.setScrollBarsShown(true, false);
        addAndMakeVisible(view);
    }
    struct Row { Source source; juce::String heading; };
    struct Rows : juce::Component, juce::TooltipClient {
        void paint(juce::Graphics& g) override {
            const auto& t = Theme::of(*this);
            const auto& p = owner->owner.project();
            for (size_t i = 0; i < owner->items.size(); ++i) {
                const auto r = juce::Rectangle<int>(0, (int) i * 20, getWidth(), 20);
                if (! r.intersects(g.getClipBounds()))
                    continue;
                const auto& row = owner->items[i];
                if (row.heading.isNotEmpty()) {
                    g.setColour(t.accent);
                    g.setFont(Theme::font(11.0f, true));
                    g.drawText(row.heading, r.withTrimmedLeft(6), juce::Justification::centredLeft);
                    continue;
                }
                const bool chosen = row.source == owner->owner.brush;
                if (chosen || (int) i == owner->hovered)
                    paint::selection(g, r.toFloat().reduced(1.0f, 0.0f), t, ! chosen);
                const auto icon = juce::Rectangle<float>(5.0f, (float) r.getY() + 3.0f, 14.0f, 14.0f);
                if (row.source.kind == ClipKind::audio)
                    icons::draw(g, Icon::audioFile, icon, t);
                else
                    paint::block(g, icon.reduced(1.0f), juce::Colour(row.source.kind == ClipKind::pattern ? p.findPattern(row.source.id)->colour : p.findAutomation(row.source.id)->colour), t, false);
                g.setColour(t.text);
                g.setFont(Theme::font(12.0f));
                g.drawText(owner->owner.nameOf(row.source), r.withTrimmedLeft(23), juce::Justification::centredLeft);
            }
        }
        const Row* rowAt(juce::Point<int> pos) const {
            const int i = pos.y / 20;
            return pos.y >= 0 && i < (int) owner->items.size() && owner->items[(size_t) i].heading.isEmpty() ? &owner->items[(size_t) i] : nullptr;
        }
        void mouseMove(const juce::MouseEvent& e) override { owner->hovered = e.y / 20; repaint(); }
        void mouseExit(const juce::MouseEvent&) override { owner->hovered = -1; repaint(); }
        void mouseDown(const juce::MouseEvent& e) override {
            const auto* row = rowAt(e.getPosition());
            if (row == nullptr)
                return;
            const auto source = row->source;
            owner->owner.setBrush(source);
            if (e.mods.isPopupMenu())
                owner->showMenu(source);
        }
        void mouseDoubleClick(const juce::MouseEvent& e) override {
            if (const auto* row = rowAt(e.getPosition()); row != nullptr && row->source.kind == ClipKind::pattern)
                owner->owner.shell.showPanel(PanelType::pianoRoll);
        }
        void mouseDrag(const juce::MouseEvent& e) override {
            const auto* row = rowAt(e.getMouseDownPosition());
            auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this);
            if (row == nullptr || container == nullptr || container->isDragAndDropActive() || e.getDistanceFromDragStart() < 5)
                return;
            const auto type = row->source.kind == ClipKind::pattern ? DragItem::Type::pattern : row->source.kind == ClipKind::automation ? DragItem::Type::automation : DragItem::Type::sample;
            const auto* sample = owner->owner.project().findSample(row->source.id);
            container->startDragging(DragItem { type, type == DragItem::Type::sample && sample != nullptr ? sample->path : juce::String(), row->source.id }.toVar(), this);
        }
        juce::String getTooltip() override { return "Click to pick what the draw tool adds, or drag it into the playlist"; }
        Picker* owner = nullptr;
    };
    void refresh() {
        const auto& p = owner.project();
        items.clear();
        items.push_back({ {}, "Patterns" });
        for (const auto& x : p.patterns)
            items.push_back({ { ClipKind::pattern, x.id }, {} });
        std::set<Id> used; // samples that only channels use stay out of the list
        for (const auto& c : *p.clips)
            if (c.kind == ClipKind::audio)
                used.insert(c.source);
        if (! used.empty())
            items.push_back({ {}, "Audio" });
        for (const auto& s : p.samples)
            if (used.count(s.id) > 0)
                items.push_back({ { ClipKind::audio, s.id }, {} });
        if (! p.automations.empty())
            items.push_back({ {}, "Automation" });
        for (const auto& a : p.automations)
            items.push_back({ { ClipKind::automation, a.id }, {} });
        layoutRows();
        rows.repaint();
    }
    void showMenu(Source source) {
        auto& s = owner.session;
        juce::PopupMenu menu;
        if (source.kind == ClipKind::audio) {
            const auto* sample = s.project().findSample(source.id);
            if (sample == nullptr)
                return;
            menu.addItem("Rename...", [this, source, &s] {
                askForText(rows, "Name", owner.nameOf(source), [source, &s](const juce::String& n) {
                    if (n.trim().isNotEmpty())
                        s.run("sample.set", makeArgs({ { "sample", source.id }, { "name", n.trim() } }));
                });
            });
            menu.addItem("Listen", [&s, path = sample->path] { s.previewSample(path); });
            menu.addItem("Use as a channel", [&s, path = sample->path] { s.addSampleChannel(path); });
            menu.addItem("Slice into a pattern", [this, &s, path = sample->path] { s.sliceFile(path); owner.shell.showPanel(PanelType::pianoRoll); });
            menu.addSeparator();
            const bool used = std::any_of(s.project().channels.begin(), s.project().channels.end(), [&](const Channel& c) { return c.sample == source.id; });
            menu.addItem("Remove from the project", ! used, false, [&s, source] { s.run("sample.remove", makeArgs({ { "sample", source.id } })); });
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(rows).withMousePosition());
            return;
        }
        const bool isPattern = source.kind == ClipKind::pattern;
        const auto set = [this, source, isPattern](const char* name, const juce::var& value) {
            owner.session.run(isPattern ? "pattern.set" : "automation.set", makeArgs({ { isPattern ? "pattern" : "automation", source.id }, { name, value } }));
        };
        menu.addItem("Rename...", [this, source, set] { askForText(rows, "Name", owner.nameOf(source), [set](const juce::String& n) { if (n.trim().isNotEmpty()) set("name", n.trim()); }); });
        menu.addSubMenu("Colour", colourMenu(isPattern ? s.project().findPattern(source.id)->colour : s.project().findAutomation(source.id)->colour, [set](juce::uint32 c) { set("colour", colourToText(c)); }));
        if (isPattern) {
            const auto& all = s.project().patterns;
            const int index = (int) (s.project().findPattern(source.id) - all.data());
            const auto move = [&s, source](int to) { s.run("pattern.move", makeArgs({ { "pattern", source.id }, { "index", to } })); };
            menu.addItem("Duplicate", [&s, source] { s.run("pattern.duplicate", makeArgs({ { "pattern", source.id } })); });
            menu.addItem("Move up", index > 0, false, [move, index] { move(index - 1); });
            menu.addItem("Move down", index + 1 < (int) all.size(), false, [move, index] { move(index + 1); });
        }
        menu.addSeparator();
        menu.addItem("Delete", ! isPattern || s.project().patterns.size() > 1, false, [this, source, isPattern] {
            owner.session.run(isPattern ? "pattern.remove" : "automation.remove", makeArgs({ { isPattern ? "pattern" : "automation", source.id } }));
        });
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(rows).withMousePosition());
    }
    void layoutRows() { rows.setSize(view.getMaximumVisibleWidth(), juce::jmax((int) items.size() * 20, view.getMaximumVisibleHeight())); }
    void paint(juce::Graphics& g) override {
        g.fillAll(Theme::of(*this).surface);
        g.setColour(Theme::of(*this).frameLine);
        g.fillRect(getWidth() - 1, 0, 1, getHeight());
    }
    void resized() override { view.setBounds(getLocalBounds().withTrimmedRight(1)); layoutRows(); }

    List& owner;
    std::vector<Row> items;
    Rows rows;
    juce::Viewport view;
    int hovered = -1;
};

// ---- Track headers ----

struct List::Headers : juce::Component, juce::SettableTooltipClient {
    explicit Headers(List& l) : owner(l) { setOpaque(true); setTooltip("Light: click to mute, right click to solo. Name: drag to reorder, double click to rename, right click for more"); }
    void paint(juce::Graphics& g) override {
        const auto& t = Theme::of(*this);
        g.fillAll(t.surfaceSunken);
        const auto& tracks = owner.project().tracks;
        for (int i = juce::jmax(0, owner.trackIndexAt(0.0f)); i < (int) tracks.size() && owner.yOf(i) < (float) getHeight(); ++i) {
            const auto& track = tracks[(size_t) i];
            const auto r = juce::Rectangle<float>(0.0f, owner.yOf(i), (float) getWidth(), (float) owner.trackHeight);
            paint::button(g, r.reduced(0.0f, 0.0f), t, paint::ButtonState::normal, 0.0f);
            g.setColour(juce::Colour(track.colour));
            g.fillRect(r.withWidth(4.0f).reduced(0.0f, 1.0f));
            paint::led(g, lightBounds(i), track.solo ? t.warning : juce::Colour(0xff4fd04a), ! track.mute, t);
            g.setFont(Theme::font(11.5f));
            g.setColour(track.mute ? t.textFaint : t.text);
            g.drawFittedText(track.name, r.withTrimmedLeft(9.0f).withTrimmedRight(20.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        }
        if (dropAt >= 0) {
            g.setColour(t.accentBright);
            g.fillRect(0.0f, owner.yOf(dropAt) - 2.0f, (float) getWidth(), 3.0f);
        }
        g.setColour(t.frameLine);
        g.fillRect(getWidth() - 1, 0, 1, getHeight());
    }
    juce::Rectangle<float> lightBounds(int i) const { return juce::Rectangle<float>(11.0f, 11.0f).withCentre({ (float) getWidth() - 12.0f, owner.yOf(i) + (float) owner.trackHeight * 0.5f }); }
    void mouseDown(const juce::MouseEvent& e) override {
        const int i = owner.trackIndexAt(e.position.y);
        if (i < 0 || i >= (int) owner.project().tracks.size())
            return;
        const auto track = owner.project().tracks[(size_t) i];
        if (e.position.x > (float) getWidth() - 22.0f) {
            const bool solo = e.mods.isPopupMenu() || e.mods.isCtrlDown();
            owner.session.run("track.set", makeArgs({ { "track", track.id }, { solo ? "solo" : "mute", solo ? ! track.solo : ! track.mute } }));
        } else if (e.mods.isPopupMenu()) {
            owner.showTrackMenu(track, *this);
        } else {
            dragged = track.id;
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (dragged == 0 || (dropAt < 0 && e.getDistanceFromDragStart() < 5))
            return;
        // The line between two tracks that is nearest to the mouse
        dropAt = juce::jlimit(0, (int) owner.project().tracks.size(), owner.trackIndexAt(e.position.y + (float) owner.trackHeight * 0.5f));
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override {
        const auto id = std::exchange(dragged, 0);
        const int to = std::exchange(dropAt, -1), from = owner.indexOfTrack(id);
        repaint();
        if (id != 0 && to >= 0 && from >= 0 && to != from && to != from + 1)
            owner.session.run("track.move", makeArgs({ { "track", id }, { "index", to > from ? to - 1 : to } }));
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        const int i = owner.trackIndexAt(e.position.y);
        if (i >= 0 && i < (int) owner.project().tracks.size() && e.position.x < (float) getWidth() - 22.0f)
            owner.renameTrack(owner.project().tracks[(size_t) i], *this);
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { owner.wheel(e, w); }
    List& owner;
    Id dragged = 0;
    int dropAt = -1;
};

// ---- Clips ----

struct List::Grid : juce::Component {
    explicit Grid(List& l) : owner(l) { setOpaque(true); addAndMakeVisible(playhead); }

    juce::Rectangle<float> boundsOf(const Clip& c) const {
        const int track = owner.indexOfTrack(c.track);
        const float x = owner.axis.x(c.start);
        return { x, owner.yOf(track), juce::jmax(4.0f, owner.axis.x(c.end()) - x), (float) owner.trackHeight - 1.0f };
    }
    const Clip* clipAt(juce::Point<float> p) const {
        const auto& clips = *owner.project().clips;
        for (auto it = clips.rbegin(); it != clips.rend(); ++it)
            if (boundsOf(*it).contains(p))
                return &*it;
        return nullptr;
    }
    static juce::Rectangle<float> bodyOf(juce::Rectangle<float> r) { return r.getHeight() > 26.0f ? r.withTrimmedTop((float) titleStrip) : r.withTrimmedTop(1.0f); }
    juce::Point<float> pointPosition(const Clip& c, juce::Rectangle<float> body, const AutomationPoint& p) const {
        return { owner.axis.x(c.start - c.offset + p.tick), body.getBottom() - 3.0f - p.value * (body.getHeight() - 6.0f) };
    }

    void paint(juce::Graphics& g) override {
        const auto& t = Theme::of(*this);
        const auto& p = owner.project();
        const auto clip = g.getClipBounds();
        g.fillAll(t.gridBack);
        paintTimeGrid(g, getLocalBounds(), owner.axis, p.beatsPerBar, t, true);
        for (int i = juce::jmax(0, owner.trackIndexAt((float) clip.getY())); i <= (int) p.tracks.size() && owner.yOf(i) < (float) clip.getBottom(); ++i) {
            g.setColour(t.gridBar.withAlpha(0.7f));
            g.fillRect((float) clip.getX(), owner.yOf(i) - 1.0f, (float) clip.getWidth(), 1.0f);
        }
        const float bottom = owner.yOf((int) p.tracks.size());
        if (bottom < (float) getHeight()) {
            g.setColour(t.surfaceSunken);
            g.fillRect(getLocalBounds().toFloat().withTop(bottom));
        }
        for (const auto& c : *p.clips)
            if (const auto r = boundsOf(c); r.getSmallestIntegerContainer().intersects(clip))
                paintClip(g, c, r, t);
        if (! marquee.isEmpty()) {
            g.setColour(t.accentBright.withAlpha(0.18f));
            g.fillRect(marquee);
            g.setColour(t.accentBright);
            g.drawRect(marquee, 1.0f);
        }
        if (! owner.dropMark.isEmpty()) {
            g.setColour(t.accentBright.withAlpha(0.3f));
            g.fillRect(owner.dropMark);
            g.setColour(t.accentBright);
            g.drawRect(owner.dropMark, 1.5f);
        }
    }

    void paintClip(juce::Graphics& g, const Clip& c, juce::Rectangle<float> r, const Theme& t) {
        const auto& p = owner.project();
        const bool selected = owner.selection.count(c.id) > 0;
        const int trackIndex = owner.indexOfTrack(c.track);
        const bool silent = c.mute || (trackIndex >= 0 && p.tracks[(size_t) trackIndex].mute);
        auto colour = owner.colourOf(c);
        if (silent)
            colour = colour.withMultipliedSaturation(0.25f).interpolatedWith(t.gridBack, 0.35f);
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(r.getSmallestIntegerContainer());

        const auto body = bodyOf(r);
        g.setColour(colour.interpolatedWith(t.gridBack, t.dark ? 0.55f : 0.62f).withAlpha(0.92f));
        g.fillRoundedRectangle(r.reduced(0.5f), 2.5f);
        if (body.getY() > r.getY() + 2.0f) { // glossy title
            paint::block(g, r.withHeight((float) titleStrip), colour, t, selected, 2.5f);
            g.setFont(Theme::font(10.0f));
            const auto ink = paint::textOn(colour);
            g.setColour(ink.withAlpha(0.8f));
            juce::Path arrow; // opens the clip menu
            arrow.addTriangle(r.getX() + 4.0f, r.getY() + 5.0f, r.getX() + 10.0f, r.getY() + 5.0f, r.getX() + 7.0f, r.getY() + 9.0f);
            if (r.getWidth() > 26.0f) {
                g.fillPath(arrow);
                g.setColour(ink);
                g.drawText(owner.nameOf({ c.kind, c.source }), r.withHeight((float) titleStrip).withTrimmedLeft(13.0f), juce::Justification::centredLeft, false);
            }
        }
        const auto ink = (t.dark ? colour.brighter(0.7f) : colour.darker(0.75f)).withAlpha(silent ? 0.5f : 0.95f);
        const auto visible = body.getIntersection(g.getClipBounds().toFloat());
        if (c.kind == ClipKind::pattern) {
            if (const auto* pattern = p.findPattern(c.source))
                paintNotes(g, c, *pattern, body, visible, ink);
        } else if (c.kind == ClipKind::audio) {
            const auto* sample = p.findSample(c.source);
            const auto data = sample != nullptr ? owner.session.samples().get(sample->path) : nullptr;
            if (data != nullptr) {
                const double seconds = data->seconds(), from = c.audioOffset / seconds, span = c.length / owner.ticksPerSecond() * p.speedOf(c) / seconds;
                juce::Graphics::ScopedSaveState inner(g);
                g.reduceClipRegion(visible.getSmallestIntegerContainer());
                const float height = body.getHeight() * juce::jlimit(0.1f, 1.0f, c.gain);
                drawWaveform(g, body.withSizeKeepingCentre(body.getWidth(), height), *data, c.reverse ? 1.0 - from : from, c.reverse ? 1.0 - from - span : from + span, ink);
                paintFades(g, c, r, body, selected, ink, t);
            } else if (sample != nullptr && owner.session.samples().state(sample->path) == SampleLibrary::State::missing) {
                g.setColour(t.danger);
                g.setFont(Theme::font(10.5f));
                g.drawText("File not found", body.reduced(4.0f, 0.0f), juce::Justification::centredLeft);
            }
        } else if (const auto* automation = p.findAutomation(c.source)) {
            juce::Path line;
            const float x0 = juce::jmax(body.getX(), visible.getX() - 2.0f), x1 = juce::jmin(body.getRight(), visible.getRight() + 2.0f);
            for (float x = x0; x <= x1; x += 2.0f) {
                const double tick = owner.axis.tick(x) - c.start + c.offset;
                const float y = body.getBottom() - 3.0f - automation->valueAt(tick) * (body.getHeight() - 6.0f);
                x == x0 ? line.startNewSubPath(x, y) : line.lineTo(x, y);
            }
            if (! line.isEmpty()) {
                auto fill = line;
                fill.lineTo(x1, body.getBottom());
                fill.lineTo(x0, body.getBottom());
                fill.closeSubPath();
                g.setColour(ink.withAlpha(0.18f));
                g.fillPath(fill);
                g.setColour(ink);
                g.strokePath(line, juce::PathStrokeType(1.4f));
            }
            for (const auto& point : *automation->points) {
                const auto at = pointPosition(c, body, point);
                g.setColour(t.surface);
                g.fillEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre(at));
                g.setColour(ink);
                g.drawEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre(at), 1.4f);
            }
        }
        g.setColour(selected ? (t.dark ? juce::Colours::white : t.playhead) : colour.darker(0.6f));
        g.drawRoundedRectangle(r.reduced(0.5f), 2.5f, selected ? 1.8f : 1.0f);
    }

    /** The middle of the handle that sets a fade, at the top of the clip. */
    juce::Point<float> fadeHandle(const Clip& c, bool out) const {
        const auto body = bodyOf(boundsOf(c));
        const float width = (float) ((out ? c.fadeOut : c.fadeIn) * owner.axis.pixelsPerTick);
        const float x = out ? juce::jmin(body.getRight() - 5.0f, body.getRight() - width) : juce::jmax(body.getX() + 5.0f, body.getX() + width);
        return { x, body.getY() + 4.0f };
    }
    bool hasFadeHandles(const Clip& c) const { return c.kind == ClipKind::audio && boundsOf(c).getWidth() > 36.0f && owner.trackHeight >= 28; }

    void paintFades(juce::Graphics& g, const Clip& c, juce::Rectangle<float>, juce::Rectangle<float> body, bool selected, juce::Colour ink, const Theme& t) {
        const auto curve = [&](float x0, float x1) { // from silent to full
            juce::Path line;
            for (int i = 0; i <= 12; ++i) {
                const float at = (float) i / 12.0f, y = body.getBottom() - std::sin(at * juce::MathConstants<float>::halfPi) * body.getHeight();
                i == 0 ? line.startNewSubPath(x0, y) : line.lineTo(x0 + (x1 - x0) * at, y);
            }
            auto shade = line;
            shade.lineTo(x0, body.getY());
            shade.closeSubPath();
            g.setColour(t.gridBack.withAlpha(0.6f));
            g.fillPath(shade);
            g.setColour(ink);
            g.strokePath(line, juce::PathStrokeType(1.3f));
        };
        const float scale = (float) owner.axis.pixelsPerTick;
        if (c.fadeIn > 0)
            curve(body.getX(), body.getX() + (float) c.fadeIn * scale);
        if (c.fadeOut > 0)
            curve(body.getRight(), body.getRight() - (float) c.fadeOut * scale);
        if (hasFadeHandles(c) && (selected || c.id == hovered))
            for (const bool out : { false, true }) {
                const auto dot = juce::Rectangle<float>(6.0f, 6.0f).withCentre(fadeHandle(c, out));
                g.setColour(t.surface);
                g.fillRect(dot);
                g.setColour(ink);
                g.drawRect(dot, 1.2f);
            }
    }

    void paintNotes(juce::Graphics& g, const Clip& c, const Pattern& pattern, juce::Rectangle<float> body, juce::Rectangle<float> visible, juce::Colour ink) {
        const int loop = pattern.lengthInTicks(owner.project().beatsPerBar);
        int low = 127, high = 0;
        std::vector<std::pair<const NoteList*, int>> rows; // drum channels get a row each, others use their keys
        int drums = 0;
        for (const auto& channel : owner.project().channels) {
            const auto& notes = pattern.notesFor(channel.id);
            if (notes.empty())
                continue;
            const bool drum = std::all_of(notes.begin(), notes.end(), [](const Note& n) { return n.key == 60; });
            rows.push_back({ &notes, drum ? drums++ : -1 });
            if (! drum)
                for (const auto& n : notes) {
                    low = juce::jmin(low, n.key);
                    high = juce::jmax(high, n.key);
                }
        }
        const int melodic = high >= low ? high - low + 1 : 0, total = juce::jmax(5, melodic + drums);
        const float unit = (body.getHeight() - 4.0f) / (float) total;
        juce::RectangleList<float> marks;
        const double firstTick = owner.axis.tick(visible.getX()) - c.start + c.offset, lastTick = owner.axis.tick(visible.getRight()) - c.start + c.offset;
        for (int repeat = juce::jmax(0, (int) (firstTick / loop)); repeat * loop < lastTick; ++repeat) {
            for (const auto& [notes, drumRow] : rows)
                for (const auto& n : *notes) {
                    const double at = c.start - c.offset + repeat * loop + n.start;
                    const float x = owner.axis.x(at), w = juce::jmax(1.0f, (float) (n.length * owner.axis.pixelsPerTick) - 0.5f);
                    if (x + w < visible.getX() || x > visible.getRight())
                        continue;
                    const int row = drumRow >= 0 ? melodic + drumRow : high - n.key;
                    marks.addWithoutMerging(juce::Rectangle<float>(x, body.getY() + 2.0f + (float) row * unit, w, juce::jlimit(1.0f, 4.0f, unit)).getIntersection(body));
                }
            if (repeat > 0) { // where the pattern starts again
                g.setColour(ink.withAlpha(0.45f));
                g.fillRect(owner.axis.x(c.start - c.offset + (double) repeat * loop), body.getY(), 1.0f, body.getHeight());
            }
        }
        g.setColour(ink);
        g.fillRectList(marks);
    }

    // Editing
    enum class Drag { none, move, right, left, marquee, erase, pan, mute, point, curve, fadeIn, fadeOut };

    bool nearMenu(const Clip& c, juce::Point<float> p) const {
        const auto r = boundsOf(c);
        return r.getWidth() > 26.0f && bodyOf(r).getY() > r.getY() + 2.0f && r.withSize(13.0f, (float) titleStrip).contains(p);
    }
    int pointAt(const Clip& c, juce::Point<float> p) const {
        const auto* automation = owner.project().findAutomation(c.source);
        const auto body = bodyOf(boundsOf(c));
        for (int i = 0; automation != nullptr && i < (int) automation->points->size(); ++i)
            if (pointPosition(c, body, (*automation->points)[(size_t) i]).getDistanceFrom(p) < 7.0f)
                return i;
        return -1;
    }
    AutomationPoint pointFrom(const Clip& c, const juce::MouseEvent& e) const {
        const auto body = bodyOf(boundsOf(c));
        const int spacing = owner.snap.grid(owner.axis, e.mods);
        const int tick = snapTick(owner.axis.tick(e.position.x), spacing) - c.start + c.offset;
        return { juce::jlimit(c.offset, c.offset + c.length, tick), juce::jlimit(0.0f, 1.0f, (body.getBottom() - 3.0f - e.position.y) / (body.getHeight() - 6.0f)), 0.0f };
    }
    void setPoints(Id automation, const std::vector<AutomationPoint>& points) {
        juce::Array<juce::var> list;
        for (const auto& p : points)
            list.add(makeArgs({ { "tick", p.tick }, { "value", p.value }, { "curve", p.curve } }));
        owner.session.run("automation.set", makeArgs({ { "automation", automation }, { "points", list } }), gesture);
    }
    void hintPoint(const Clip& c, float value) {
        const auto* a = owner.project().findAutomation(c.source);
        if (a == nullptr)
            return;
        if (const auto* spec = owner.project().findParam(a->target, a->param))
            owner.shell.setHint(a->name + ": " + displayValue(*spec, spec->denormalise(value)));
    }

    void mouseMove(const juce::MouseEvent& e) override {
        const auto* c = clipAt(e.position);
        auto shape = juce::MouseCursor::NormalCursor;
        if (c != nullptr && owner.tool != Tool::slice && owner.tool != Tool::mute && ! nearMenu(*c, e.position)) {
            const auto r = boundsOf(*c);
            const float edge = juce::jmin(7.0f, r.getWidth() * 0.3f);
            const bool inBody = c->kind == ClipKind::automation && bodyOf(r).contains(e.position);
            shape = e.position.x > r.getRight() - edge ? juce::MouseCursor::RightEdgeResizeCursor : e.position.x < r.getX() + edge ? juce::MouseCursor::LeftEdgeResizeCursor
                   : inBody ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::DraggingHandCursor;
        }
        const Id over = c != nullptr ? c->id : 0;
        if (c != nullptr && hasFadeHandles(*c) && owner.tool != Tool::slice && owner.tool != Tool::mute
            && juce::jmin(fadeHandle(*c, false).getDistanceFrom(e.position), fadeHandle(*c, true).getDistanceFrom(e.position)) < 6.0f)
            shape = juce::MouseCursor::PointingHandCursor;
        if (std::exchange(hovered, over) != over)
            repaint();
        setMouseCursor(shape);
        if (c == nullptr)
            owner.shell.setHint(owner.tool == Tool::draw ? "Click to add " + owner.nameOf(owner.brush) + "   " + formatPosition(owner.axis.tick(e.position.x), owner.project().beatsPerBar)
                                                         : formatPosition(owner.axis.tick(e.position.x), owner.project().beatsPerBar));
    }

    void mouseDown(const juce::MouseEvent& e) override {
        owner.grabKeyboardFocus();
        gesture = owner.session.newGesture();
        start = e.position;
        drag = Drag::none;
        original.clear();
        moved = false;
        if (e.mods.isMiddleButtonDown()) {
            drag = Drag::pan;
            panFrom = { (float) owner.axis.first, owner.scrollY };
            return;
        }
        const auto* found = clipAt(e.position);
        const auto c = found != nullptr ? std::optional<Clip>(*found) : std::nullopt;
        if (c && e.mods.isLeftButtonDown() && nearMenu(*c, e.position)) {
            owner.selection = { c->id };
            owner.repaint();
            owner.showClipMenu(*c, *this);
            return;
        }
        if (e.mods.isPopupMenu()) {
            if (c && c->kind == ClipKind::automation)
                if (const int index = pointAt(*c, e.position); index >= 0) {
                    auto points = *owner.project().findAutomation(c->source)->points;
                    if (points.size() > 1) {
                        points.erase(points.begin() + index);
                        setPoints(c->source, points);
                    }
                    return;
                }
            drag = Drag::erase;
            eraseAt(e.position);
            return;
        }
        if (owner.tool == Tool::slice) {
            if (c) {
                const int at = snapTick(owner.axis.tick(e.position.x), owner.snap.grid(owner.axis, e.mods));
                if (at > c->start && at < c->end())
                    owner.session.run("clip.split", makeArgs({ { "clip", c->id }, { "at", at } }));
            }
            return;
        }
        if (owner.tool == Tool::mute) {
            drag = Drag::mute;
            muteTo = ! (c && c->mute);
            muteAt(e.position);
            return;
        }
        if (! c && (owner.tool == Tool::select || e.mods.isCtrlDown())) {
            drag = Drag::marquee;
            kept = e.mods.isShiftDown() ? owner.selection : std::set<Id> {};
            owner.selection = kept;
            owner.repaint();
            return;
        }
        if (! c) {
            owner.place(owner.brush, e.position);
            const auto chosen = owner.selectedClips();
            if (! chosen.empty()) {
                original = chosen;
                drag = Drag::move;
            }
            owner.repaint();
            return;
        }
        if (e.mods.isCtrlDown()) {
            if (! owner.selection.erase(c->id))
                owner.selection.insert(c->id);
            owner.repaint();
            return;
        }
        if (owner.selection.count(c->id) == 0)
            owner.selection = { c->id };
        owner.setBrush({ c->kind, c->source });
        const auto r = boundsOf(*c);
        const float edge = juce::jmin(7.0f, r.getWidth() * 0.3f);
        if (c->kind == ClipKind::automation && bodyOf(r).contains(e.position) && owner.tool == Tool::draw) {
            pointClip = *c;
            auto points = *owner.project().findAutomation(c->source)->points;
            pointIndex = pointAt(*c, e.position);
            if (pointIndex < 0 && e.mods.isAltDown()) { // bend the segment under the pointer
                const double tick = owner.axis.tick(e.position.x) - c->start + c->offset;
                for (int i = 0; i + 1 < (int) points.size(); ++i)
                    if (tick >= points[(size_t) i].tick && tick < points[(size_t) i + 1].tick) {
                        pointIndex = i;
                        curveFrom = points[(size_t) i].curve;
                        drag = Drag::curve;
                    }
                owner.repaint();
                return;
            }
            if (pointIndex < 0) {
                const auto added = pointFrom(*c, e);
                const auto at = std::find_if(points.begin(), points.end(), [&](const auto& p) { return p.tick >= added.tick; });
                pointIndex = (int) (at - points.begin());
                if (at != points.end() && at->tick == added.tick)
                    at->value = added.value;
                else
                    points.insert(at, added);
                setPoints(c->source, points);
                hintPoint(*c, added.value);
            }
            drag = Drag::point;
            owner.repaint();
            return;
        }
        if (hasFadeHandles(*c))
            for (const bool out : { false, true })
                if (fadeHandle(*c, out).getDistanceFrom(e.position) < 6.0f) {
                    drag = out ? Drag::fadeOut : Drag::fadeIn;
                    pointClip = *c;
                    owner.repaint();
                    return;
                }
        drag = e.position.x > r.getRight() - edge ? Drag::right : e.position.x < r.getX() + edge ? Drag::left : Drag::move;
        if (e.mods.isShiftDown() && drag == Drag::move) {
            const auto ids = owner.addClips(owner.selectedClips(), gesture);
            owner.selection = { ids.begin(), ids.end() };
        }
        original = owner.selectedClips();
        owner.repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        const auto delta = e.position - start;
        const int spacing = owner.snap.grid(owner.axis, e.mods);
        switch (drag) {
            case Drag::none: return;
            case Drag::erase: eraseAt(e.position); return;
            case Drag::mute: muteAt(e.position); return;
            case Drag::pan:
                owner.axis.first = juce::jmax(0.0, panFrom.x - delta.x / owner.axis.pixelsPerTick);
                owner.scrollY = panFrom.y - delta.y;
                owner.axisChanged();
                return;
            case Drag::marquee:
                marquee = juce::Rectangle<float>(start, e.position);
                owner.selection = kept;
                for (const auto& c : *owner.project().clips)
                    if (boundsOf(c).intersects(marquee))
                        owner.selection.insert(c.id);
                owner.repaint();
                return;
            case Drag::point: {
                const auto* a = owner.project().findAutomation(pointClip.source);
                if (a == nullptr || pointIndex >= (int) a->points->size())
                    return;
                auto points = *a->points;
                auto target = pointFrom(pointClip, e);
                target.curve = points[(size_t) pointIndex].curve;
                const int low = pointIndex > 0 ? points[(size_t) pointIndex - 1].tick + 1 : 0;
                const int high = pointIndex + 1 < (int) points.size() ? points[(size_t) pointIndex + 1].tick - 1 : std::numeric_limits<int>::max();
                target.tick = juce::jlimit(low, juce::jmax(low, high), target.tick);
                points[(size_t) pointIndex] = target;
                setPoints(pointClip.source, points);
                hintPoint(pointClip, target.value);
                return;
            }
            case Drag::fadeIn:
            case Drag::fadeOut: {
                const bool out = drag == Drag::fadeOut;
                const int tick = snapTick(owner.axis.tick(e.position.x), spacing);
                const int other = out ? pointClip.fadeIn : pointClip.fadeOut;
                const int fade = juce::jlimit(0, pointClip.length - other, out ? pointClip.end() - tick : tick - pointClip.start);
                juce::Array<juce::var> list { makeArgs({ { "id", pointClip.id }, { out ? "fadeOut" : "fadeIn", fade } }) };
                owner.session.run("clips.set", makeArgs({ { "clips", list } }), gesture);
                owner.shell.setHint(juce::String(out ? "Fade out: " : "Fade in: ") + juce::String((double) fade / ticksPerBeat, 2) + " beats");
                return;
            }
            case Drag::curve: {
                const auto* a = owner.project().findAutomation(pointClip.source);
                if (a == nullptr || pointIndex + 1 >= (int) a->points->size())
                    return;
                auto points = *a->points;
                const float rising = points[(size_t) pointIndex + 1].value >= points[(size_t) pointIndex].value ? 1.0f : -1.0f;
                points[(size_t) pointIndex].curve = juce::jlimit(-1.0f, 1.0f, curveFrom + rising * delta.y / 60.0f);
                setPoints(pointClip.source, points);
                return;
            }
            default: break;
        }
        if (original.empty() || std::any_of(original.begin(), original.end(), [&](const Clip& c) { return owner.indexOfTrack(c.track) < 0; })) // undone meanwhile
            return;
        int ticks = juce::roundToInt(delta.x / owner.axis.pixelsPerTick);
        if (! moved && std::abs(delta.x) < 4.0f)
            ticks = 0;
        else
            moved = true;
        if (spacing > 1)
            ticks = juce::roundToInt((double) ticks / spacing) * spacing;
        auto changed = original;
        if (drag == Drag::move) {
            int earliest = std::numeric_limits<int>::max(), top = std::numeric_limits<int>::max(), bottom = 0;
            for (const auto& c : original) {
                earliest = juce::jmin(earliest, c.start);
                top = juce::jmin(top, owner.indexOfTrack(c.track));
                bottom = juce::jmax(bottom, owner.indexOfTrack(c.track));
            }
            ticks = juce::jmax(ticks, -earliest);
            const auto& tracks = owner.project().tracks;
            const int rows = juce::jlimit(-top, (int) tracks.size() - 1 - bottom, owner.trackIndexAt(e.position.y) - owner.trackIndexAt(start.y));
            for (auto& c : changed) {
                c.start += ticks;
                c.track = tracks[(size_t) (owner.indexOfTrack(c.track) + rows)].id;
            }
        } else {
            for (auto& c : changed) {
                const int shortest = juce::jmin(c.length, spacing > 1 ? spacing : 10);
                if (drag == Drag::right) {
                    c.length = juce::jmax(shortest, c.length + ticks);
                    continue;
                }
                // The left edge: the content stays where it is in time
                int shift = juce::jlimit(-c.start, c.length - shortest, ticks);
                if (c.kind == ClipKind::audio) {
                    const double ticksPerFileSecond = owner.ticksPerSecond() / owner.project().speedOf(c);
                    shift = juce::jmax(shift, -(int) (c.audioOffset * ticksPerFileSecond));
                    c.audioOffset = juce::jmax(0.0, c.audioOffset + shift / ticksPerFileSecond);
                } else if (c.kind == ClipKind::pattern) {
                    const int loop = patternLength(owner.project(), c.source);
                    c.offset = (((c.offset + shift) % loop) + loop) % loop;
                } else {
                    shift = juce::jmax(shift, -c.offset);
                    c.offset += shift;
                }
                c.start += shift;
                c.length -= shift;
            }
        }
        owner.setClips(changed, gesture);
        owner.shell.setHint(owner.nameOf({ changed.front().kind, changed.front().source }) + "   " + formatPosition(changed.front().start, owner.project().beatsPerBar) + "   "
                            + juce::String((double) changed.front().length / owner.project().ticksPerBar(), 2) + " bars");
    }

    void mouseUp(const juce::MouseEvent&) override {
        drag = Drag::none;
        marquee = {};
        owner.repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        const auto* c = clipAt(e.position);
        if (c != nullptr && c->kind == ClipKind::pattern && e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu() && owner.tool != Tool::slice && owner.tool != Tool::mute) {
            owner.session.selectPattern(c->source);
            // Straight to the notes: the first channel that has some
            if (const auto* pattern = owner.project().findPattern(c->source); pattern != nullptr && pattern->notesFor(owner.session.currentChannel()).empty())
                for (const auto& channel : owner.project().channels)
                    if (! pattern->notesFor(channel.id).empty()) {
                        owner.session.selectChannel(channel.id);
                        break;
                    }
            owner.shell.showPanel(PanelType::pianoRoll);
        } else if (c != nullptr && c->kind == ClipKind::audio && e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu() && (owner.tool == Tool::draw || owner.tool == Tool::select)) {
            owner.showClipSettings(*c);
        }
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { owner.wheel(e, w); }

    void eraseAt(juce::Point<float> p) { if (const auto* c = clipAt(p)) owner.removeClips({ c->id }, gesture); }
    void muteAt(juce::Point<float> p) {
        if (const auto* c = clipAt(p); c != nullptr && c->mute != muteTo) {
            juce::Array<juce::var> list { makeArgs({ { "id", c->id }, { "mute", muteTo } }) };
            owner.session.run("clips.set", makeArgs({ { "clips", list } }), gesture);
        }
    }

    List& owner;
    Playhead playhead;
    Drag drag = Drag::none;
    juce::Point<float> start, panFrom;
    std::vector<Clip> original;
    std::set<Id> kept;
    juce::Rectangle<float> marquee;
    juce::String gesture;
    Clip pointClip;
    int pointIndex = -1;
    float curveFrom = 0.0f;
    Id hovered = 0;
    bool moved = false, muteTo = true;
};

// ---- Panel ----

List::List(Shell& s) : Panel(s), snap(session, "playlistSnap"), ruler(session, axis, true) {
    setName("Playlist");
    setOpaque(true); // what is behind is not drawn again for every step of the playhead
    setWantsKeyboardFocus(true);
    brush = { ClipKind::pattern, session.currentPattern() };
    picker = std::make_unique<Picker>(*this);
    headers = std::make_unique<Headers>(*this);
    grid = std::make_unique<Grid>(*this);
    grid->setComponentID("playlistGrid"); // for automated tests
    headers->setComponentID("playlistTracks");
    drawTool.onClick = [this] { setTool(Tool::draw); };
    selectTool.onClick = [this] { setTool(Tool::select); };
    sliceTool.onClick = [this] { setTool(Tool::slice); };
    muteTool.onClick = [this] { setTool(Tool::mute); };
    addTrack.onClick = [this] { shell.commands().invokeDirectly(app::addTrack, true); };
    ruler.onSeek = [this](int tick) { session.setSongMode(true); session.seek(tick); };
    for (auto* b : { &horizontal, &vertical }) {
        b->setAutoHide(false);
        b->addListener(this);
        b->setWantsKeyboardFocus(false);
    }
    for (auto* c : std::initializer_list<juce::Component*> { &drawTool, &selectTool, &sliceTool, &muteTool, &snap, picker.get(), headers.get(), grid.get(), &addTrack, &ruler, &horizontal, &vertical })
        addAndMakeVisible(*c);
    setTool(Tool::draw);
    picker->refresh();
    setSize(900, 420);
}

void List::setTool(Tool t) {
    tool = t;
    drawTool.setToggleState(t == Tool::draw, juce::dontSendNotification);
    selectTool.setToggleState(t == Tool::select, juce::dontSendNotification);
    sliceTool.setToggleState(t == Tool::slice, juce::dontSendNotification);
    muteTool.setToggleState(t == Tool::mute, juce::dontSendNotification);
}

void List::setBrush(const Source& source) {
    brush = source;
    if (source.kind == ClipKind::pattern)
        session.selectPattern(source.id);
    picker->repaint();
}

int List::defaultLength(const Source& s) const {
    if (s.kind == ClipKind::pattern)
        return patternLength(project(), s.id);
    if (s.kind == ClipKind::audio)
        if (const auto* sample = project().findSample(s.id))
            if (const auto data = session.samples().getNow(sample->path))
                return juce::jmax(1, juce::roundToInt(data->seconds() * ticksPerSecond()));
    if (s.kind == ClipKind::automation)
        if (const auto* a = project().findAutomation(s.id); a != nullptr && ! a->points->empty())
            return juce::jmax(project().ticksPerBar(), a->points->back().tick);
    return project().ticksPerBar() * 4;
}

juce::String List::nameOf(const Source& s) const {
    if (s.kind == ClipKind::pattern)
        if (const auto* p = project().findPattern(s.id))
            return p->name;
    if (s.kind == ClipKind::audio)
        if (const auto* a = project().findSample(s.id))
            return a->name;
    if (s.kind == ClipKind::automation)
        if (const auto* a = project().findAutomation(s.id))
            return a->name;
    return {};
}

juce::Colour List::colourOf(const Clip& c) const {
    if (c.kind == ClipKind::pattern)
        if (const auto* p = project().findPattern(c.source))
            return juce::Colour(p->colour);
    if (c.kind == ClipKind::automation)
        if (const auto* a = project().findAutomation(c.source))
            return juce::Colour(a->colour);
    const auto* track = project().findTrack(c.track);
    return juce::Colour(track != nullptr ? track->colour : paletteColour(0));
}

std::vector<Clip> List::selectedClips() const {
    std::vector<Clip> result;
    for (const auto& c : *project().clips)
        if (selection.count(c.id) > 0)
            result.push_back(c);
    return result;
}

std::vector<Id> List::addClips(const std::vector<Clip>& clips, const juce::String& gesture) {
    static const char* const kinds[] = { "pattern", "audio", "automation" };
    juce::Array<juce::var> list;
    for (const auto& c : clips)
        list.add(makeArgs({ { "kind", kinds[(int) c.kind] }, { "source", c.source }, { "track", c.track }, { "start", c.start }, { "length", c.length }, { "offset", c.offset },
                            { "audioOffset", c.audioOffset }, { "gain", c.gain }, { "mute", c.mute }, { "speed", c.speed }, { "tempo", c.tempo }, { "pitch", c.pitch },
                            { "keepPitch", c.keepPitch }, { "reverse", c.reverse }, { "fadeIn", c.fadeIn }, { "fadeOut", c.fadeOut } }));
    const auto result = session.run("clips.add", makeArgs({ { "clips", list } }), gesture);
    std::vector<Id> ids;
    if (const auto* array = result.output["ids"].getArray())
        for (const auto& id : *array)
            ids.push_back((int) id);
    return ids;
}

void List::setClips(const std::vector<Clip>& clips, const juce::String& gesture) {
    juce::Array<juce::var> list;
    for (const auto& c : clips)
        list.add(makeArgs({ { "id", c.id }, { "track", c.track }, { "start", c.start }, { "length", c.length }, { "offset", c.offset }, { "audioOffset", c.audioOffset } }));
    session.run("clips.set", makeArgs({ { "clips", list } }), gesture);
}

void List::removeClips(const std::vector<Id>& ids, const juce::String& gesture) {
    if (! ids.empty())
        session.run("clips.remove", makeArgs({ { "ids", makeIdList(ids) } }), gesture);
}

void List::place(const Source& source, juce::Point<float> at) {
    const int row = trackIndexAt(at.y);
    if (row < 0 || row >= (int) project().tracks.size() || nameOf(source).isEmpty())
        return;
    Clip c;
    c.kind = source.kind;
    c.source = source.id;
    c.track = project().tracks[(size_t) row].id;
    c.start = snapTickDown(axis.tick(juce::jmax(0.0f, at.x)), snap.grid(axis));
    c.length = defaultLength(source);
    const auto ids = addClips({ c }, grid->gesture.isNotEmpty() ? grid->gesture : session.newGesture());
    selection = { ids.begin(), ids.end() };
    if (! session.isPlaying() && ! session.songMode())
        session.setSongMode(true);
}

// ---- Drag and drop ----

bool List::isInterestedInDragSource(const SourceDetails& d) {
    const auto item = DragItem::from(d);
    return item && (item->type == DragItem::Type::sample || item->type == DragItem::Type::pattern || item->type == DragItem::Type::automation);
}

bool List::isInterestedInFileDrag(const juce::StringArray& files) {
    return std::all_of(files.begin(), files.end(), [this](const auto& f) { return session.samples().canRead(juce::File(f)); });
}

void List::dropPosition(juce::Point<float> p) {
    const auto local = p - grid->getPosition().toFloat();
    const int row = trackIndexAt(local.y), spacing = snap.grid(axis);
    dropMark = row < 0 || row >= (int) project().tracks.size() || local.x < 0.0f ? juce::Rectangle<float>()
             : juce::Rectangle<float>(axis.x(snapTickDown(axis.tick(local.x), spacing)), yOf(row), 60.0f, (float) trackHeight);
    grid->repaint();
}

void List::dropSample(const juce::String& path, juce::Point<float> p) {
    session.projectStore().beginTransaction("Add audio clip");
    const auto sample = session.run("sample.add", makeArgs({ { "path", path } }));
    if (sample.ok())
        place({ ClipKind::audio, sample.id() }, p - grid->getPosition().toFloat());
    session.projectStore().commitTransaction();
    if (sample.ok())
        setBrush({ ClipKind::audio, sample.id() });
}

void List::itemDropped(const SourceDetails& d) {
    dropMark = {};
    grid->gesture.clear();
    const auto item = DragItem::from(d);
    const auto at = d.localPosition.toFloat();
    if (item->type == DragItem::Type::sample)
        dropSample(item->value, at);
    else
        place({ item->type == DragItem::Type::pattern ? ClipKind::pattern : ClipKind::automation, item->id }, at - grid->getPosition().toFloat());
    repaint();
}

void List::filesDropped(const juce::StringArray& files, int x, int y) {
    dropMark = {};
    grid->gesture.clear();
    auto at = juce::Point<int>(x, y).toFloat();
    for (const auto& f : files) { // several files go on tracks below each other
        dropSample(f, at);
        at.y += (float) trackHeight;
    }
    repaint();
}

// ---- Menus ----

void List::makeUnique(const Clip& c) {
    session.projectStore().beginTransaction("Make unique");
    const auto copy = session.run("pattern.duplicate", makeArgs({ { "pattern", c.source } }));
    if (copy.ok()) {
        auto clip = c;
        clip.source = copy.id();
        removeClips({ c.id });
        addClips({ clip }, {});
    }
    session.projectStore().commitTransaction();
    if (copy.ok())
        session.selectPattern(copy.id());
}

void List::showClipMenu(const Clip& c, juce::Component& at) {
    const auto& t = theme();
    juce::PopupMenu menu;
    menu.addSectionHeader(nameOf({ c.kind, c.source }));
    const auto item = [&](const juce::String& text, Icon icon, std::function<void()> action) {
        menu.addItem(juce::PopupMenu::Item(text).setImage(icon != Icon::count ? icons::create(icon, t) : nullptr).setAction(std::move(action)));
    };
    item(c.mute ? "Unmute" : "Mute", Icon::mute, [this, c] {
        juce::Array<juce::var> list { makeArgs({ { "id", c.id }, { "mute", ! c.mute } }) };
        session.run("clips.set", makeArgs({ { "clips", list } }));
    });
    if (c.kind == ClipKind::pattern) {
        item("Edit notes", Icon::pianoRoll, [this, c] { session.selectPattern(c.source); shell.showPanel(PanelType::pianoRoll); });
        item("Make unique", Icon::plus, [this, c] { makeUnique(c); });
    }
    if (c.kind == ClipKind::audio) {
        item("Clip settings...", Icon::settings, [this, c] { showClipSettings(c); });
        if (const auto* sample = project().findSample(c.source))
            item("Use as a channel", Icon::drum, [this, path = sample->path] { session.addSampleChannel(path); });
        if (const auto* sample = project().findSample(c.source))
            item("Slice into a pattern", Icon::slice, [this, path = sample->path] { session.sliceFile(path); shell.showPanel(PanelType::pianoRoll); });
    }
    item("Repeat to fill 8 bars", Icon::count, [this, c] {
        std::vector<Clip> copies;
        for (int at2 = c.end(); at2 < c.start + project().ticksPerBar() * 8 && copies.size() < 64; at2 += c.length) {
            copies.push_back(c);
            copies.back().start = at2;
        }
        if (! copies.empty())
            addClips(copies, {});
    });
    if (c.kind != ClipKind::automation) {
        std::vector<Id> ids { c.id };
        if (selection.count(c.id) > 0)
            for (const auto& s : selectedClips())
                if (s.id != c.id)
                    ids.push_back(s.id);
        item(ids.size() > 1 ? "Render selection to an audio clip" : "Render to an audio clip", Icon::audioFile, [this, ids] { session.renderClips(ids); });
    }
    menu.addSeparator();
    item("Delete", Icon::close, [this, c] { removeClips({ c.id }); });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(at).withMousePosition());
}

void List::showClipSettings(const Clip& c) {
    const auto visible = grid->boundsOf(c).getSmallestIntegerContainer().getIntersection(grid->getLocalBounds());
    sonarium::showClipSettings(session, c.id, grid->localAreaToGlobal(visible));
}

void List::renameTrack(const PlaylistTrack& track, juce::Component& at) {
    askForText(at, "Track name", track.name, [this, id = track.id](const juce::String& n) {
        if (n.trim().isNotEmpty())
            session.run("track.set", makeArgs({ { "track", id }, { "name", n.trim() } }));
    });
}

void List::showTrackMenu(const PlaylistTrack& track, juce::Component& at) {
    const auto set = [this, id = track.id](const char* name, const juce::var& value) { session.run("track.set", makeArgs({ { "track", id }, { name, value } })); };
    juce::PopupMenu menu;
    menu.addSectionHeader(track.name);
    menu.addItem("Rename...", [this, &at, track] { renameTrack(track, at); });
    menu.addSubMenu("Colour", colourMenu(track.colour, [set](juce::uint32 c) { set("colour", colourToText(c)); }));
    juce::PopupMenu mixer;
    for (const auto& m : project().mixer)
        mixer.addItem(m.name, true, m.id == track.mixerTrack, [set, id = m.id] { set("mixerTrack", id); });
    menu.addSubMenu("Send audio clips to", mixer);
    menu.addItem("Select all clips on this track", [this, id = track.id] {
        selection.clear();
        for (const auto& c : *project().clips)
            if (c.track == id)
                selection.insert(c.id);
        repaint();
    });
    menu.addSeparator();
    const int index = indexOfTrack(track.id);
    const auto move = [this, id = track.id](int to) { session.run("track.move", makeArgs({ { "track", id }, { "index", to } })); };
    menu.addItem("Insert track above", [this, index] { session.run("track.add", makeArgs({ { "index", index } })); });
    menu.addItem("Move up", index > 0, false, [move, index] { move(index - 1); });
    menu.addItem("Move down", index + 1 < (int) project().tracks.size(), false, [move, index] { move(index + 1); });
    menu.addSeparator();
    menu.addItem("Delete track", project().tracks.size() > 1, false, [this, id = track.id] { session.run("track.remove", makeArgs({ { "track", id } })); });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(at).withMousePosition());
}

// ---- Editing ----

bool List::canEdit(EditAction a) const {
    switch (a) {
        case EditAction::paste: return ! clipboard.empty();
        case EditAction::selectAll: return ! project().clips->empty();
        case EditAction::quantize: return false;
        default: return ! selection.empty();
    }
}

void List::edit(EditAction a) {
    const auto chosen = selectedClips();
    const auto extent = [&](const std::vector<Clip>& list) {
        juce::Range<int> range(list.front().start, list.front().end());
        for (const auto& c : list)
            range = range.getUnionWith({ c.start, c.end() });
        return range;
    };
    const auto insert = [&](std::vector<Clip> list, int at) {
        const int from = extent(list).getStart();
        std::erase_if(list, [this](const Clip& c) { return indexOfTrack(c.track) < 0 || nameOf({ c.kind, c.source }).isEmpty(); });
        for (auto& c : list)
            c.start += at - from;
        if (list.empty())
            return;
        const auto ids = addClips(list, {});
        selection = { ids.begin(), ids.end() };
        repaint();
    };
    const int bar = project().ticksPerBar();
    const auto after = [&](const std::vector<Clip>& list) {
        const auto r = extent(list);
        const int unit = r.getLength() < bar ? ticksPerBeat : bar;
        return r.getStart() + (r.getLength() + unit - 1) / unit * unit;
    };
    switch (a) {
        case EditAction::cut:
        case EditAction::copy:
            if (! chosen.empty())
                clipboard = chosen;
            if (a == EditAction::cut)
                removeClips({ selection.begin(), selection.end() });
            break;
        case EditAction::paste:
            if (! clipboard.empty())
                insert(clipboard, ! chosen.empty() ? after(chosen) : snapTickDown(session.songMode() ? session.position() : 0.0, bar));
            break;
        case EditAction::duplicate:
            if (! chosen.empty())
                insert(chosen, after(chosen));
            break;
        case EditAction::remove: removeClips({ selection.begin(), selection.end() }); break;
        case EditAction::selectAll:
            for (const auto& c : *project().clips)
                selection.insert(c.id);
            repaint();
            break;
        case EditAction::quantize: break;
    }
}

// ---- Updates ----

void List::projectChanged(const Project&, const Project& now) {
    std::erase_if(selection, [&](Id id) { return now.findClip(id) == nullptr; });
    if (nameOf(brush).isEmpty())
        brush = { ClipKind::pattern, session.currentPattern() };
    picker->refresh();
    if (ruler.getHeight() != ruler.idealHeight())
        resized();
    updateScrollBars();
    repaint();
}

void List::selectionChanged() {
    if (brush.kind == ClipKind::pattern || nameOf(brush).isEmpty())
        brush = { ClipKind::pattern, session.currentPattern() };
    picker->refresh();
}

void List::frame() {
    const bool song = session.songMode();
    if (song && followPlayhead(session, axis, session.position(), grid->getWidth()))
        axisChanged();
    grid->playhead.setVisible(song);
    if (song)
        grid->playhead.place(axis.x(session.position()), grid->getHeight());
}

void List::axisChanged() {
    scrollY = juce::jlimit(0.0f, juce::jmax(0.0f, (float) ((int) project().tracks.size() * trackHeight + 30 - grid->getHeight())), scrollY);
    updateScrollBars();
    repaint();
}

void List::updateScrollBars() {
    const double end = juce::jmax((double) project().songLength() + project().ticksPerBar() * 8.0, axis.first + axis.visible(grid->getWidth()));
    horizontal.setRangeLimits(0.0, end, juce::dontSendNotification);
    horizontal.setCurrentRange(axis.first, axis.visible(grid->getWidth()), juce::dontSendNotification);
    horizontal.setSingleStepSize(project().ticksPerBar());
    vertical.setRangeLimits(0.0, juce::jmax((int) project().tracks.size() * trackHeight + 30, grid->getHeight()), juce::dontSendNotification);
    vertical.setCurrentRange(scrollY, grid->getHeight(), juce::dontSendNotification);
    vertical.setSingleStepSize(trackHeight);
    addTrack.setTopLeftPosition(grid->getX() - headerWidth + 2, grid->getY() + juce::roundToInt(yOf((int) project().tracks.size())) + 3);
    addTrack.setVisible(grid->getBounds().getVerticalRange().contains(addTrack.getBounds().getVerticalRange()));
}

void List::scrollBarMoved(juce::ScrollBar* bar, double from) {
    if (bar == &horizontal)
        axis.first = juce::jmax(0.0, from);
    else
        scrollY = (float) from;
    axisChanged();
}

void List::wheel(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const auto position = e.getEventRelativeTo(grid.get()).position;
    const float amount = w.isReversed ? -w.deltaY : w.deltaY;
    if (e.mods.isCtrlDown()) {
        axis.zoom(std::pow(1.6, amount * 2.0), juce::jmax(0.0f, position.x), 0.0006, 0.4);
    } else if (e.mods.isAltDown()) {
        const float row = (position.y + scrollY) / (float) trackHeight;
        trackHeight = juce::jlimit(20, 120, trackHeight + (amount > 0.0f ? 4 : -4));
        scrollY = row * (float) trackHeight - position.y;
    } else if (e.mods.isShiftDown() || ! juce::approximatelyEqual(w.deltaX, 0.0f)) {
        axis.first = juce::jmax(0.0, axis.first - (juce::approximatelyEqual(w.deltaX, 0.0f) ? amount : -w.deltaX) * 260.0 / axis.pixelsPerTick);
    } else {
        scrollY -= amount * 220.0f;
    }
    axisChanged();
}

void List::paint(juce::Graphics& g) {
    const auto& t = theme();
    g.fillAll(t.surfaceSunken);
    paint::toolbar(g, getLocalBounds().withHeight(29), t);
}

void List::resized() {
    auto r = getLocalBounds();
    auto bar = r.removeFromTop(29).reduced(4, 3);
    for (auto* b : { &drawTool, &selectTool, &sliceTool, &muteTool }) {
        b->setBounds(bar.removeFromLeft(24));
        bar.removeFromLeft(3);
    }
    snap.setBounds(bar.removeFromLeft(124));
    picker->setBounds(r.removeFromLeft(getWidth() > 520 ? pickerWidth : 0));
    const int size = getLookAndFeel().getDefaultScrollbarWidth();
    horizontal.setBounds(r.removeFromBottom(size).withTrimmedLeft(headerWidth).withTrimmedRight(size));
    vertical.setBounds(r.removeFromRight(size));
    ruler.setBounds(r.removeFromTop(ruler.idealHeight()).withTrimmedLeft(headerWidth));
    headers->setBounds(r.removeFromLeft(headerWidth));
    grid->setBounds(r);
    addTrack.setSize(98, 23);
    axisChanged();
}

} // namespace

std::unique_ptr<Panel> createPlaylist(Shell& s) { return std::make_unique<List>(s); }

} // namespace sonarium
