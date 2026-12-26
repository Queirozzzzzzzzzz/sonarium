#include "modules/Panels.h"
#include "ui/components/Controls.h"
#include "ui/components/Timeline.h"
#include "vocals/Catalogue.h"
#include "vocals/Phonemes.h"
#include "vocals/VocalEngine.h"

namespace sonarium {
namespace {

using Vocals::State;

const ParamSpec& expressionSpec() {
    static const ParamSpec spec { "expression", "Expression", 0.0f, 1.0f, 0.5f };
    return spec;
}
const ParamSpec& transposeSpec() {
    static const ParamSpec spec { "transpose", "Transpose", -24.0f, 24.0f, 0.0f, {}, ParamSpec::Scale::integer };
    return spec;
}

/** Asks for lyrics and where their rhythm comes from. */
class LyricsForm : public juce::Component {
public:
    /** Returns what is wrong, or nothing. A channel of 0 means even syllables. */
    using Add = std::function<juce::String(const juce::String& text, Id channel, const juce::String& bars)>;

    LyricsForm(const Project& p, const juce::String& lyrics, int bar, Add a) : add(std::move(a)), firstBar(bar) {
        text.setMultiLine(true, true);
        text.setReturnKeyStartsNewLine(true);
        text.setFont(Theme::font(13.0f));
        text.setText(lyrics, false);
        text.setTextToShowWhenEmpty("One line for each phrase", juce::Colours::grey);
        text.setTitle("Lyrics");
        rhythm.addItem("Even syllables", 1);
        for (const auto& c : p.channels) {
            channels.push_back(c.id);
            rhythm.addItem("Notes of " + c.name, 1 + (int) channels.size());
        }
        rhythm.setTooltip("Even syllables can be moved afterwards. With the notes of a channel, every syllable takes the next note that it plays on the playlist: divide words with hyphens, as in le-ga-cy");
        rhythm.onChange = [this] { showBars(); };
        rhythm.setSelectedId(1, juce::dontSendNotification);
        for (auto* l : { &rhythmLabel, &barsLabel, &problem })
            l->setFont(Theme::font(12.0f));
        rhythmLabel.setText("Rhythm", juce::dontSendNotification);
        problem.setJustificationType(juce::Justification::topLeft);
        problem.setMinimumHorizontalScale(1.0f);
        ok.onClick = [this] {
            const int chosen = rhythm.getSelectedId() - 2;
            const auto wrong = add(text.getText(), chosen < 0 ? 0 : channels[(size_t) chosen], bars.getText().trim());
            problem.setColour(juce::Label::textColourId, Theme::of(*this).danger);
            problem.setText(wrong, juce::dontSendNotification);
            if (wrong.isEmpty())
                if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                    box->dismiss();
        };
        for (auto* c : std::initializer_list<juce::Component*> { &text, &rhythmLabel, &rhythm, &barsLabel, &bars, &problem, &ok })
            addAndMakeVisible(*c);
        showBars();
        setSize(420, 300);
    }
    void parentHierarchyChanged() override {
        if (isShowing())
            text.grabKeyboardFocus();
    }
    void resized() override {
        auto r = getLocalBounds().reduced(6);
        auto bottom = r.removeFromBottom(34);
        ok.setBounds(bottom.removeFromRight(80).withSizeKeepingCentre(80, 26));
        problem.setBounds(bottom.withTrimmedRight(6));
        auto line = r.removeFromBottom(30).withTrimmedTop(6);
        rhythmLabel.setBounds(line.removeFromLeft(54));
        rhythm.setBounds(line.removeFromLeft(190));
        barsLabel.setBounds(line.removeFromLeft(74));
        bars.setBounds(line);
        text.setBounds(r);
    }

private:
    void showBars() {
        const bool notes = rhythm.getSelectedId() > 1;
        barsLabel.setText(notes ? "Only bars" : "From bar", juce::dontSendNotification);
        bars.setTooltip(notes ? "Such as 9-16 25-40. Empty for all notes of the channel" : "Where the first line starts. Lines with a time, as in .lrc files, start there");
        bars.setText(notes ? juce::String() : juce::String(firstBar), false);
    }
    Add add;
    int firstBar;
    std::vector<Id> channels;
    juce::TextEditor text, bars;
    juce::ComboBox rhythm;
    juce::Label rhythmLabel, barsLabel, problem;
    juce::TextButton ok { "Add" };
};

class VocalPanel : public Panel, private juce::ListBoxModel {
public:
    explicit VocalPanel(Shell&);

    void projectChanged(const Project&, const Project&) override { dirty = true; }
    void projectClosing() override { track = phrase = 0; dirty = true; }
    void vocalsChanged() override { dirty = true; }
    void transportChanged() override { showTransport(); }
    void visibilityChanged() override { dirty = true; }
    void lookAndFeelChanged() override { dirty = true; }
    void frame() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool canEdit(EditAction a) const override { return (a == EditAction::remove || a == EditAction::selectAll) && ! rows.empty(); }
    void edit(EditAction) override;

private:
    struct Lane;
    struct Row { Id id; State state; juce::String bar, text; };

    const VocalTrack* vocal() const { return session.project().findVocal(track); }
    const VocalPhrase* current() const { return session.project().findPhrase(phrase); }
    juce::Colour colour() const;

    void refresh();
    void showPhrase();
    void showStatus();
    void showTransport();
    void setTrack(const char* name, const juce::var& value, const juce::String& key = {});
    void setPhrase(const char* name, const juce::var& value, const juce::String& key = {});
    void selectPhrase(Id);
    void selectSyllable(int);
    std::vector<Id> selected() const;
    void addTrack();
    void showTrackMenu();
    void showLyricsMenu();
    void askForLyrics(const juce::String& text);
    void play();
    void newTake();
    void storeSounds();

    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem(int, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged(int) override;
    void listBoxItemClicked(int, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { play(); }
    juce::String getTooltipForRow(int) override;
    juce::String getNameForRow(int row) override { return juce::isPositiveAndBelow(row, (int) rows.size()) ? rows[(size_t) row].text : juce::String(); }

    static constexpr int toolbarHeight = 29, statusHeight = 34, listWidth = 268, wordsHeight = 62;

    Id track = 0, phrase = 0;
    int syllable = 0;
    std::pair<Id, int> shown; // the phrase and syllable in the text fields
    bool dirty = true, ready = true;
    int frames = 0;
    std::vector<Row> rows;
    std::vector<Id> tracks;

    juce::ComboBox trackBox, engineBox, voiceBox, deliveryBox;
    ToolButton addButton { "Add vocal track", Icon::plus, "Add a vocal track" }, menuButton { "Vocal track", Icon::settings, "Rename, delete or route the vocal track" };
    ToolButton lyricsButton { "Lyrics", Icon::note, "Add lyrics: type, paste or open a file", true };
    ValueControl transpose { ValueControl::Style::number, transposeSpec() }, expression { ValueControl::Style::knob, expressionSpec() };
    SnapBox snap;
    juce::ListBox list;
    std::unique_ptr<Lane> lane;
    juce::Label wordsLabel, soundsLabel, status;
    juce::TextEditor words, sounds;
    juce::TextButton playButton { "Play" }, takeButton { "New take" }, renderButton { "Render" }, cancelButton { "Cancel" }, setupButton { "Set up..." };
    double progress = 0.0;
    juce::ProgressBar bar { progress };
    std::unique_ptr<juce::FileChooser> chooser;
};

/** The syllables of the phrase as blocks: left and right in time, up and down in pitch. */
struct VocalPanel::Lane : juce::Component, juce::SettableTooltipClient {
    static constexpr int keysWidth = 34;

    explicit Lane(VocalPanel& p) : panel(p) {
        setComponentID("syllables");
        setTitle("Syllables");
        setTooltip("Drag a syllable to change its time and pitch, or its right edge to change its length. Shift moves the whole phrase, Alt ignores the grid");
        setOpaque(true);
        setWantsKeyboardFocus(true);
        addChildComponent(playhead);
    }
    /** Shows the whole phrase, with some space around it. */
    void fit() {
        const auto* x = panel.current();
        if (x == nullptr || x->syllables.empty() || dragging || getWidth() <= keysWidth)
            return;
        const int barTicks = panel.session.project().ticksPerBar();
        const double span = juce::jmax(barTicks, x->length() + ticksPerBeat * 3 / 2);
        axis.first = juce::jmax(0, x->start - ticksPerBeat / 2);
        axis.pixelsPerTick = (getWidth() - keysWidth) / span;
        const auto [low, high] = std::minmax_element(x->syllables.begin(), x->syllables.end(), [](const auto& a, const auto& b) { return a.key < b.key; });
        const int count = juce::jmax(15, high->key - low->key + 9);
        keyHeight = (float) getHeight() / (float) count;
        top = juce::jlimit(count - 1, juce::jmax(count - 1, 127), (low->key + high->key + count) / 2);
        repaint();
    }
    float yOf(int key) const { return (float) (top - key) * keyHeight; }
    juce::Rectangle<float> boundsOf(const VocalPhrase& x, const Syllable& s) const {
        const float left = keysWidth + axis.x(x.start + s.start);
        return { left, yOf(s.key), juce::jmax(4.0f, (float) (s.length * axis.pixelsPerTick)), keyHeight };
    }
    int syllableAt(const VocalPhrase& x, juce::Point<float> p) const {
        for (int i = (int) x.syllables.size(); --i >= 0;)
            if (boundsOf(x, x.syllables[(size_t) i]).expanded(0.0f, juce::jmax(0.0f, (18.0f - keyHeight) / 2.0f)).contains(p))
                return i;
        return -1;
    }
    bool onEdge(const juce::Rectangle<float>& r, juce::Point<float> p) const { return p.x > r.getRight() - juce::jmin(7.0f, r.getWidth() * 0.35f); }

    void paint(juce::Graphics& g) override {
        const auto& t = Theme::of(*this);
        const auto area = getLocalBounds().withTrimmedLeft(keysWidth);
        g.fillAll(t.gridBack);
        const auto* x = panel.current();
        if (x == nullptr) {
            g.setColour(t.textMuted);
            g.setFont(Theme::font(12.0f));
            g.drawFittedText(panel.vocal() == nullptr ? "Add a vocal track with +, then its lyrics" : "Press Lyrics to write what this voice sings", getLocalBounds().reduced(20), juce::Justification::centred, 3);
            return;
        }
        for (int key = top; key >= 0 && yOf(key) < (float) getHeight(); --key) {
            const auto row = area.toFloat().withY(yOf(key)).withHeight(keyHeight);
            if (isBlackKey(key)) {
                g.setColour(t.gridShade.darker(0.03f));
                g.fillRect(row);
            }
            g.setColour(key % 12 == 0 ? t.gridBeat : t.gridStep.withMultipliedAlpha(0.8f));
            g.fillRect(row.withTop(row.getBottom() - 1.0f));
        }
        paintTimeGrid(g, area, axis, panel.session.project().beatsPerBar, t, false);
        g.setColour(t.surface);
        g.fillRect(0, 0, keysWidth, getHeight());
        g.setColour(t.line);
        g.fillRect(keysWidth - 1, 0, 1, getHeight());
        g.setFont(Theme::font(10.5f));
        const int every = keyHeight >= 11.0f ? 1 : 12;
        for (int key = top; key >= 0 && yOf(key) < (float) getHeight(); --key)
            if (every == 1 ? ! isBlackKey(key) : key % 12 == 0) {
                g.setColour(t.textMuted);
                g.drawText(keyName(key), juce::Rectangle<float>(0.0f, yOf(key) - 2.0f, (float) keysWidth - 6.0f, keyHeight + 4.0f), juce::Justification::centredRight, false);
            }
        const auto base = panel.colour();
        g.saveState();
        g.reduceClipRegion(area);
        for (size_t i = 0; i < x->syllables.size(); ++i) {
            const auto& s = x->syllables[i];
            const auto r = boundsOf(*x, s);
            paint::block(g, r, base, t, (int) i == panel.syllable);
            if (s.joined && i > 0) { // a line to the syllable before it in the same word
                const auto before = boundsOf(*x, x->syllables[i - 1]);
                g.setColour(base.withAlpha(0.8f));
                g.drawLine({ before.getRight(), before.getCentreY(), r.getX(), r.getCentreY() }, 1.5f);
            }
            const float size = juce::jlimit(9.0f, 13.0f, keyHeight - 2.0f);
            g.setFont(Theme::font(size));
            const int width = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), s.text) + 6;
            const bool fits = keyHeight >= 12.0f && (float) width <= r.getWidth() + 2.0f;
            g.setColour(fits ? paint::textOn(base) : t.text);
            g.drawText(s.text, fits ? r.reduced(3.0f, 0.0f) : juce::Rectangle<float>(r.getX(), r.getY() - size - 3.0f, (float) width, size + 3.0f), juce::Justification::centredLeft, false);
        }
        g.restoreState();
    }
    void resized() override { fit(); }

    void mouseMove(const juce::MouseEvent& e) override {
        const auto* x = panel.current();
        const int i = x != nullptr ? syllableAt(*x, e.position) : -1;
        setMouseCursor(i < 0 ? juce::MouseCursor::NormalCursor : onEdge(boundsOf(*x, x->syllables[(size_t) i]), e.position) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        grabKeyboardFocus();
        held = -1;
        const auto* x = panel.current();
        if (x == nullptr)
            return;
        const int i = syllableAt(*x, e.position);
        if (i < 0)
            return;
        panel.selectSyllable(i);
        if (! e.mods.isLeftButtonDown())
            return;
        held = i;
        original = *x;
        resizing = onEdge(boundsOf(*x, x->syllables[(size_t) i]), e.position);
        whole = e.mods.isShiftDown();
        gesture = panel.session.newGesture();
        dragging = true;
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        const auto* x = panel.current();
        if (held < 0 || x == nullptr || x->id != original.id || x->syllables.size() != original.syllables.size())
            return;
        const int grid = panel.snap.grid(axis, e.mods);
        const int moved = juce::roundToInt((e.position.x - e.mouseDownPosition.x) / axis.pixelsPerTick);
        const int higher = juce::roundToInt((e.mouseDownPosition.y - e.position.y) / keyHeight);
        auto changed = original.syllables;
        auto& s = changed[(size_t) held];
        const int at = original.start + s.start;
        if (resizing) {
            const int room = held + 1 < (int) changed.size() ? changed[(size_t) held + 1].start - s.start : maxPatternTicks - s.start;
            s.length = juce::jlimit(1, room, juce::jmax(grid, snapTick(at + s.length + moved, grid) - at));
        } else if (whole) {
            int up = higher;
            for (const auto& other : original.syllables)
                up = juce::jlimit(-other.key, 127 - other.key, up);
            for (auto& other : changed)
                other.key += up;
            const int start = juce::jlimit(0, maxPhraseStart, original.start + (moved == 0 ? 0 : snapTick(at + moved, grid) - at));
            if (start != x->start)
                panel.session.run("vocal.setPhrase", makeArgs({ { "phrase", original.id }, { "start", start } }), gesture);
        } else {
            const int before = held > 0 ? changed[(size_t) held - 1].start + ticksPerStep / 4 : -original.start;
            const int after = held + 1 < (int) changed.size() ? changed[(size_t) held + 1].start - ticksPerStep / 4 : maxPatternTicks - s.length;
            if (moved != 0 && before <= after)
                s.start = juce::jlimit(before, after, snapTick(at + moved, grid) - original.start);
            s.key = juce::jlimit(0, 127, s.key + higher);
        }
        send(changed, whole ? 0 : original.start);
    }
    void mouseUp(const juce::MouseEvent&) override {
        dragging = false;
        held = -1;
        fit();
    }
    bool keyPressed(const juce::KeyPress& k) override {
        const auto* x = panel.current();
        const int step = k == juce::KeyPress::upKey ? 1 : k == juce::KeyPress::downKey ? -1 : 0;
        if (x == nullptr || ! juce::isPositiveAndBelow(panel.syllable, (int) x->syllables.size()))
            return false;
        if (k == juce::KeyPress::leftKey || k == juce::KeyPress::rightKey) {
            panel.selectSyllable(juce::jlimit(0, (int) x->syllables.size() - 1, panel.syllable + (k == juce::KeyPress::rightKey ? 1 : -1)));
            return true;
        }
        if (step == 0)
            return false;
        auto changed = x->syllables;
        auto& s = changed[(size_t) panel.syllable];
        s.key = juce::jlimit(0, 127, s.key + step);
        gesture = "vocalKey" + juce::String(x->id) + "/" + juce::String(panel.syllable);
        send(changed, x->start);
        return true;
    }
    /** Sends all syllables, so that a drag can also give back what it took from their neighbours. `start` is where they
        are counted from, or 0 for the phrase as it is. */
    void send(const std::vector<Syllable>& changed, int start) {
        const auto* x = panel.current();
        if (x == nullptr)
            return;
        const int offset = whole && dragging ? 0 : start - x->start;
        bool same = true;
        juce::Array<juce::var> items;
        for (int i = 0; i < (int) changed.size(); ++i) {
            const auto& s = changed[(size_t) i];
            const auto& now = x->syllables[(size_t) i];
            same = same && s.start + offset == now.start && s.length == now.length && s.key == now.key;
            items.add(makeArgs({ { "index", i }, { "start", s.start + offset }, { "length", s.length }, { "key", s.key } }));
        }
        if (! same)
            panel.session.run("vocal.setSyllables", makeArgs({ { "phrase", x->id }, { "syllables", items } }), gesture);
        repaint();
    }
    void showPlayhead() {
        const bool visible = panel.session.isPlaying() && panel.session.songMode() && panel.current() != nullptr;
        const float at = keysWidth + axis.x(panel.session.position());
        playhead.setVisible(visible && at >= (float) keysWidth && at < (float) getWidth());
        if (playhead.isVisible())
            playhead.place(at, getHeight());
    }

    VocalPanel& panel;
    TimeAxis axis;
    Playhead playhead;
    float keyHeight = 12.0f;
    int top = 72, held = -1;
    bool dragging = false, resizing = false, whole = false;
    VocalPhrase original;
    juce::String gesture;
};

VocalPanel::VocalPanel(Shell& s) : Panel(s), snap(s.session(), "vocalSnap") {
    setName("Vocals");
    setOpaque(true);
    lane = std::make_unique<Lane>(*this);

    trackBox.setTooltip("The vocal track shown here");
    trackBox.setTextWhenNothingSelected("No vocal track");
    trackBox.onChange = [this] {
        if (const int i = trackBox.getSelectedId() - 1; juce::isPositiveAndBelow(i, (int) tracks.size())) {
            track = tracks[(size_t) i];
            phrase = 0;
            refresh();
        }
    };
    addButton.onClick = [this] { addTrack(); };
    menuButton.onClick = [this] { showTrackMenu(); };
    lyricsButton.onClick = [this] { showLyricsMenu(); };
    int id = 1;
    for (const auto& e : vocalEngines())
        engineBox.addItem(e.name, id++);
    engineBox.onChange = [this] { setTrack("engine", vocalEngines()[(size_t) juce::jmax(0, engineBox.getSelectedId() - 1)].id); };
    voiceBox.setTooltip("Voice. All are presets that come with the model");
    voiceBox.onChange = [this] {
        const auto* v = vocal();
        const auto* engine = v != nullptr ? findVocalEngine(v->engine) : nullptr;
        if (engine != nullptr && juce::isPositiveAndBelow(voiceBox.getSelectedId() - 1, (int) engine->voices.size()))
            setTrack("voice", engine->voices[(size_t) voiceBox.getSelectedId() - 1].id);
    };
    deliveryBox.setTooltip("Rap: pitch as in speech, around the notes. Sung: the notes as written. Spoken: natural speech on the beat");
    deliveryBox.onChange = [this] { setTrack("delivery", deliveryNames()[deliveryBox.getSelectedId() - 1]); };
    transpose.setTooltip("Semitones up or down, to suit the voice");
    transpose.formatter = [](float v) { const int n = juce::roundToInt(v); return (n > 0 ? "+" : "") + juce::String(n) + " st"; };
    transpose.onChange = [this](float v, const juce::String& key) { setTrack("transpose", juce::roundToInt(v), key); };

    list.setModel(this);
    list.setComponentID("phrases");
    list.setTitle("Phrases");
    list.setRowHeight(22);
    list.setMultipleSelectionEnabled(true);
    list.setOutlineThickness(0);

    expression.setTooltip("Expression: how far the voice moves away from an even tone");
    expression.onChange = [this](float v, const juce::String& key) { setPhrase("expression", v, key); };
    for (auto* l : { &wordsLabel, &soundsLabel, &status }) {
        l->setFont(Theme::font(12.0f));
        l->setMinimumHorizontalScale(0.8f);
    }
    wordsLabel.setText("Words", juce::dontSendNotification);
    words.setTitle("Words");
    words.setComponentID("words");
    words.setTooltip("The words of this phrase. Hyphens divide a word into syllables, as in le-ga-cy");
    words.onReturnKey = [this] { lane->grabKeyboardFocus(); }; // stores the words, as losing the focus does
    words.onFocusLost = [this] {
        if (const auto* x = current(); x != nullptr && words.getText().trim() != x->text()) {
            if (session.run("vocal.setPhrase", makeArgs({ { "phrase", x->id }, { "text", words.getText().trim() }, { "fit", true } })).ok())
                syllable = 0;
            refresh();
        }
    };
    sounds.setTitle("Pronunciation");
    sounds.setComponentID("sounds");
    sounds.setTooltip("How the selected word is spoken, in ARPAbet: L EH1 G AH0 S IY0. The digit marks the stress of a vowel. Empty it to use the dictionary again");
    sounds.onReturnKey = [this] { lane->grabKeyboardFocus(); };
    sounds.onFocusLost = [this] { storeSounds(); };
    for (auto* e : { &words, &sounds })
        e->onEscapeKey = [this] { showPhrase(); lane->grabKeyboardFocus(); };

    playButton.setTooltip("Plays the song from this phrase");
    playButton.onClick = [this] { play(); };
    takeButton.setTooltip("Renders the selected phrases once more, with a different result");
    takeButton.onClick = [this] { newTake(); };
    renderButton.onClick = [this] { session.renderVocals(phrasesToRender(session.project())); };
    cancelButton.onClick = [this] { session.cancelVocals(); };
    setupButton.onClick = [this] { shell.commands().invokeDirectly(app::vocalSettings, true); };
    for (auto* c : std::initializer_list<juce::Component*> { &trackBox, &addButton, &menuButton, &lyricsButton, &engineBox, &voiceBox, &deliveryBox, &transpose, &snap, &list, lane.get(), &wordsLabel, &words, &soundsLabel,
                                                             &sounds, &expression, &status, &playButton, &takeButton, &renderButton })
        addAndMakeVisible(*c);
    for (auto* c : std::initializer_list<juce::Component*> { &cancelButton, &setupButton, &bar })
        addChildComponent(*c);
    for (auto* c : std::initializer_list<juce::Component*> { &trackBox, &engineBox, &voiceBox, &deliveryBox, &playButton, &takeButton, &renderButton, &cancelButton, &setupButton })
        c->setWantsKeyboardFocus(false);
    setSize(860, 430);
}

juce::Colour VocalPanel::colour() const {
    const auto* v = vocal();
    const auto* t = v != nullptr ? session.project().findTrack(v->track) : nullptr;
    return t != nullptr ? juce::Colour(t->colour) : theme().accentBright;
}

void VocalPanel::frame() {
    if (dirty)
        refresh();
    lane->showPlayhead();
    if (++frames % 6 == 0)
        showStatus();
}

void VocalPanel::refresh() {
    dirty = false;
    const auto& p = session.project();
    if (vocal() == nullptr)
        track = p.vocals.empty() ? 0 : p.vocals.front().id;
    const auto* v = vocal();
    tracks.clear();
    trackBox.clear(juce::dontSendNotification);
    for (const auto& x : p.vocals) {
        tracks.push_back(x.id);
        trackBox.addItem(x.name.isNotEmpty() ? x.name : "Vocals", (int) tracks.size());
        if (x.id == track)
            trackBox.setSelectedId((int) tracks.size(), juce::dontSendNotification);
    }
    for (auto* c : std::initializer_list<juce::Component*> { &trackBox, &menuButton, &lyricsButton, &engineBox, &voiceBox, &deliveryBox, &transpose })
        c->setEnabled(v != nullptr);

    rows.clear();
    voiceBox.clear(juce::dontSendNotification);
    deliveryBox.clear(juce::dontSendNotification);
    engineBox.setSelectedId(0, juce::dontSendNotification);
    if (v != nullptr) {
        if (const auto* engine = findVocalEngine(v->engine)) {
            engineBox.setSelectedId((int) (engine - vocalEngines().data()) + 1, juce::dontSendNotification);
            engineBox.setTooltip(engine->description);
            for (size_t i = 0; i < engine->voices.size(); ++i)
                voiceBox.addItem(engine->voices[i].name, (int) i + 1);
            if (const auto* voice = engine->findVoice(v->voice))
                voiceBox.setSelectedId((int) (voice - engine->voices.data()) + 1, juce::dontSendNotification);
            for (const auto d : engine->deliveries)
                deliveryBox.addItem(d == VocalDelivery::rap ? "Rap" : d == VocalDelivery::sung ? "Sung" : "Spoken", (int) d + 1);
            deliveryBox.setSelectedId((int) v->delivery + 1, juce::dontSendNotification);
        }
        transpose.setValue((float) v->transpose);
        for (const auto& x : *v->phrases)
            rows.push_back({ x.id, Vocals::stateOf(p, *v, x), formatPosition(x.start, p.beatsPerBar).upToLastOccurrenceOf(":", false, false), x.text() });
    }
    list.updateContent();
    int row = -1;
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].id == phrase)
            row = (int) i;
    if (row < 0) {
        phrase = rows.empty() ? 0 : rows.front().id;
        row = rows.empty() ? -1 : 0;
        syllable = 0;
    }
    if (row >= 0 && ! list.isRowSelected(row))
        list.selectRow(row);
    list.repaint();
    ready = v == nullptr || VocalSetup::isInstalled(v->engine);
    showPhrase();
    showStatus();
    showTransport();
}

void VocalPanel::showPhrase() {
    const auto* x = current();
    for (auto* c : std::initializer_list<juce::Component*> { &words, &sounds, &expression })
        c->setEnabled(x != nullptr);
    if (! words.hasKeyboardFocus(true) || shown.first != phrase) // do not disturb who is typing
        words.setText(x != nullptr ? x->text() : juce::String(), false);
    expression.setValue(x != nullptr ? x->expression : 0.5f);
    juce::String name, spoken;
    bool known = true;
    if (x != nullptr) {
        syllable = juce::jlimit(0, juce::jmax(0, (int) x->syllables.size() - 1), syllable);
        for (const auto& w : Vocals::words(*x))
            if (syllable >= w.first && syllable < w.first + w.count) {
                name = Phonemes::plain(w.text);
                spoken = w.phonemes.joinIntoString(" ");
                known = ! w.phonemes.isEmpty();
            }
    }
    soundsLabel.setText(name.isEmpty() ? "Sounds" : name, juce::dontSendNotification);
    soundsLabel.setColour(juce::Label::textColourId, known ? theme().text : theme().danger);
    sounds.setTextToShowWhenEmpty(known ? "" : "Not in the dictionary: write its sounds, such as L EH1 G AH0 S IY0", theme().danger);
    if (! sounds.hasKeyboardFocus(true) || shown != std::pair(phrase, syllable))
        sounds.setText(spoken, false);
    shown = { phrase, syllable };
    lane->fit();
    lane->repaint();
}

void VocalPanel::showStatus() {
    const auto* job = session.vocalJob();
    const bool busy = job != nullptr;
    juce::String text;
    if (busy) {
        const auto now = job->status();
        progress = now.progress;
        text = now.text;
        list.repaint();
    } else if (vocal() == nullptr) {
        text = "Vocals are made on this computer, without the internet";
    } else if (! ready) {
        text = "The files for this engine are not installed. Lyrics can be written without them";
    } else {
        int left = 0;
        for (const auto& r : rows)
            left += r.state != State::current;
        text = rows.empty() ? juce::String() : juce::String(rows.size()) + (rows.size() == 1 ? " phrase, " : " phrases, ") + (left == 0 ? juce::String("all rendered") : juce::String(left) + " to render");
    }
    status.setText(text, juce::dontSendNotification);
    bar.setVisible(busy);
    cancelButton.setVisible(busy);
    setupButton.setVisible(! busy && ! ready);
    renderButton.setVisible(! busy && ready);
    takeButton.setVisible(! busy && ready);
    const bool some = ! rows.empty();
    renderButton.setEnabled(std::any_of(rows.begin(), rows.end(), [](const Row& r) { return r.state != State::current; }) || (! busy && some && session.project().vocals.size() > 1 && ! phrasesToRender(session.project()).empty()));
    renderButton.setTooltip("Makes the audio of all phrases that are new or were changed, and puts it on the playlist");
    takeButton.setEnabled(some);
    playButton.setEnabled(some);
}

void VocalPanel::showTransport() { playButton.setButtonText(session.isPlaying() ? "Stop" : "Play"); }

void VocalPanel::setTrack(const char* name, const juce::var& value, const juce::String& key) {
    auto args = makeArgs({ { "vocal", track } });
    args.getDynamicObject()->setProperty(name, value);
    session.run("vocal.setTrack", args, key);
}

void VocalPanel::setPhrase(const char* name, const juce::var& value, const juce::String& key) {
    auto args = makeArgs({ { "phrase", phrase } });
    args.getDynamicObject()->setProperty(name, value);
    session.run("vocal.setPhrase", args, key);
}

void VocalPanel::storeSounds() {
    const auto* x = current();
    const auto written = sounds.getText().trim().toUpperCase();
    if (x == nullptr)
        return;
    for (const auto& w : Vocals::words(*x))
        if (syllable >= w.first && syllable < w.first + w.count && written != w.phonemes.joinIntoString(" "))
            session.run("vocal.setPhrase", makeArgs({ { "phrase", x->id }, { "pronounce", Phonemes::plain(w.text) + " = " + written } }));
    showPhrase();
}

void VocalPanel::selectPhrase(Id id) {
    if (phrase == id)
        return;
    phrase = id;
    syllable = 0;
    showPhrase();
}

void VocalPanel::selectSyllable(int index) {
    syllable = index;
    showPhrase();
}

std::vector<Id> VocalPanel::selected() const {
    std::vector<Id> result;
    for (int i = 0; i < list.getNumSelectedRows(); ++i)
        if (const int row = list.getSelectedRow(i); juce::isPositiveAndBelow(row, (int) rows.size()))
            result.push_back(rows[(size_t) row].id);
    return result;
}

void VocalPanel::edit(EditAction a) {
    if (a == EditAction::selectAll)
        list.selectRangeOfRows(0, (int) rows.size() - 1);
    else if (const auto ids = selected(); a == EditAction::remove && ! ids.empty())
        session.run("vocal.removePhrases", makeArgs({ { "ids", makeIdList(ids) } }));
}

// ---- Tracks and lyrics ----

void VocalPanel::addTrack() {
    if (const auto added = session.run("vocal.addTrack", makeArgs({})); added.ok()) {
        track = added.id();
        phrase = 0;
        refresh();
    }
}

void VocalPanel::showTrackMenu() {
    const auto* v = vocal();
    if (v == nullptr)
        return;
    juce::PopupMenu menu, targets;
    menu.addItem("Rename...", [safe = SafePointer(this), id = v->id, name = v->name] {
        if (safe)
            askForText(safe->trackBox, "Vocal track", name, [safe, id](const juce::String& text) {
                if (safe && text.trim().isNotEmpty())
                    safe->session.run("vocal.setTrack", makeArgs({ { "vocal", id }, { "name", text.trim() } }));
            });
    });
    for (const auto& t : session.project().tracks)
        targets.addItem(t.name, true, t.id == v->track, [safe = SafePointer(this), id = t.id] { if (safe) safe->setTrack("track", id); });
    menu.addSubMenu("Playlist track", targets);
    menu.addSeparator();
    for (const bool keep : { true, false })
        menu.addItem(keep ? "Delete, keep the audio" : "Delete", [safe = SafePointer(this), id = v->id, keep] {
            if (safe)
                safe->session.run("vocal.removeTrack", makeArgs({ { "vocal", id }, { "keepAudio", keep } }));
        });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(menuButton));
}

void VocalPanel::showLyricsMenu() {
    juce::PopupMenu menu;
    menu.addItem("Type or paste lyrics...", [safe = SafePointer(this)] { if (safe) safe->askForLyrics({}); });
    menu.addItem("Open a lyrics file (.txt, .lrc)...", [safe = SafePointer(this)] {
        if (! safe)
            return;
        safe->chooser = std::make_unique<juce::FileChooser>("Open lyrics", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.txt;*.lrc");
        safe->chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe](const juce::FileChooser& c) {
            const auto file = c.getResult();
            if (! safe || file == juce::File())
                return;
            if (file.getSize() > 1000000)
                safe->session.post("This file is too large for lyrics", true);
            else
                safe->askForLyrics(file.loadFileAsString());
        });
    });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(lyricsButton));
}

void VocalPanel::askForLyrics(const juce::String& text) {
    const auto* v = vocal();
    if (v == nullptr)
        return;
    const int barTicks = session.project().ticksPerBar();
    int end = 0;
    for (const auto& x : *v->phrases)
        end = juce::jmax(end, x.end());
    auto form = std::make_unique<LyricsForm>(session.project(), text, (end + barTicks - 1) / barTicks + 1, [safe = SafePointer(this), id = v->id](const juce::String& lyrics, Id channel, const juce::String& bars) -> juce::String {
        if (! safe)
            return {};
        auto args = makeArgs({ { "vocal", id }, { "text", lyrics } });
        if (channel != 0) {
            args.getDynamicObject()->setProperty("channel", channel);
            if (bars.isNotEmpty())
                args.getDynamicObject()->setProperty("bars", bars);
        } else {
            args.getDynamicObject()->setProperty("bar", juce::jlimit(1, 60000, bars.getIntValue()));
        }
        const auto added = safe->session.run(channel != 0 ? "vocal.fromNotes" : "vocal.importLyrics", args);
        if (! added.ok())
            return added.error();
        safe->track = id;
        safe->phrase = (int) added.output["ids"][0];
        safe->refresh();
        return {};
    });
    juce::CallOutBox::launchAsynchronously(std::move(form), lyricsButton.getScreenBounds(), nullptr);
}

// ---- Listening ----

void VocalPanel::play() {
    if (session.isPlaying()) {
        session.stop();
        return;
    }
    if (const auto* x = current()) {
        session.setSongMode(true);
        session.seek(x->start);
        session.togglePlay();
    }
}

void VocalPanel::newTake() {
    const auto ids = selected();
    const auto gesture = session.newGesture();
    for (const auto id : ids)
        if (const auto* x = session.project().findPhrase(id))
            session.run("vocal.setPhrase", makeArgs({ { "phrase", id }, { "seed", x->seed < std::numeric_limits<int>::max() ? x->seed + 1 : 0 } }), gesture);
    if (! ids.empty())
        session.renderVocals(ids);
}

// ---- The list of phrases ----

void VocalPanel::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool isSelected) {
    if (! juce::isPositiveAndBelow(row, (int) rows.size()))
        return;
    const auto& t = theme();
    const auto& item = rows[(size_t) row];
    auto r = juce::Rectangle<float>(0.0f, 0.0f, (float) w, (float) h);
    if (isSelected)
        paint::selection(g, r, t, false);
    const auto* job = session.vocalJob();
    const bool waiting = job != nullptr && job->isWaiting(item.id);
    paint::led(g, r.removeFromLeft(20.0f).withSizeKeepingCentre(9.0f, 9.0f), waiting ? t.accentBright : item.state == State::outdated ? t.warning : t.leaf, waiting || item.state != State::empty, t);
    g.setFont(Theme::font(12.0f));
    g.setColour(t.textMuted);
    g.drawText(item.bar, r.removeFromLeft(42.0f), juce::Justification::centredLeft);
    g.setColour(t.text);
    g.drawText(item.text, r.withTrimmedRight(4.0f), juce::Justification::centredLeft);
}

juce::String VocalPanel::getTooltipForRow(int row) {
    if (! juce::isPositiveAndBelow(row, (int) rows.size()))
        return {};
    const auto& item = rows[(size_t) row];
    return item.text + (item.state == State::empty ? "\nNot rendered yet" : item.state == State::outdated ? "\nChanged since it was rendered" : "\nRendered");
}

void VocalPanel::selectedRowsChanged(int row) {
    if (juce::isPositiveAndBelow(row, (int) rows.size()))
        selectPhrase(rows[(size_t) row].id);
}

void VocalPanel::listBoxItemClicked(int, const juce::MouseEvent& e) {
    if (! e.mods.isPopupMenu())
        return;
    const bool free = ready && session.vocalJob() == nullptr;
    const auto ids = selected();
    juce::PopupMenu menu;
    menu.addItem("Play from here", [safe = SafePointer(this)] { if (safe) safe->play(); });
    menu.addItem("Render", free, false, [safe = SafePointer(this), ids] { if (safe) safe->session.renderVocals(ids); });
    menu.addItem("New take", free, false, [safe = SafePointer(this)] { if (safe) safe->newTake(); });
    menu.addSeparator();
    menu.addItem("Delete", [safe = SafePointer(this)] { if (safe) safe->edit(EditAction::remove); });
    menu.showMenuAsync(juce::PopupMenu::Options());
}

// ---- Layout ----

void VocalPanel::paint(juce::Graphics& g) {
    const auto& t = theme();
    g.fillAll(t.surface);
    paint::toolbar(g, getLocalBounds().withHeight(toolbarHeight), t);
    paint::toolbar(g, getLocalBounds().withTop(getHeight() - statusHeight), t);
    g.setColour(t.line);
    g.fillRect(list.getRight(), toolbarHeight, 1, getHeight() - toolbarHeight - statusHeight);
}

void VocalPanel::resized() {
    auto r = getLocalBounds();
    auto tools = r.removeFromTop(toolbarHeight).reduced(4, 3);
    snap.setBounds(tools.removeFromRight(juce::jmin(116, tools.getWidth() / 5)));
    tools.removeFromRight(4);
    const auto place = [&](juce::Component& c, int w) { c.setBounds(tools.removeFromLeft(juce::jmin(w, tools.getWidth()))); tools.removeFromLeft(4); };
    const int flexible = juce::jlimit(70, 170, (tools.getWidth() - 344) / 2);
    place(trackBox, juce::jmin(150, flexible));
    place(addButton, 24);
    place(menuButton, 24);
    place(lyricsButton, lyricsButton.idealWidth(23));
    place(engineBox, 104);
    place(voiceBox, flexible);
    place(deliveryBox, 76);
    place(transpose, 46);

    auto bottom = r.removeFromBottom(statusHeight).reduced(6, 5);
    const auto button = [&](juce::Component& c, int w) { c.setBounds(bottom.removeFromRight(w)); bottom.removeFromRight(6); };
    button(renderButton, 84);
    cancelButton.setBounds(renderButton.getBounds());
    setupButton.setBounds(renderButton.getBounds());
    button(bar, 150);
    takeButton.setBounds(bar.getBounds().removeFromRight(84));
    playButton.setBounds(bar.getBounds().removeFromLeft(60));
    bar.setBounds(bar.getBounds().withTrimmedLeft(66).reduced(0, 3));
    status.setBounds(bottom);

    list.setBounds(r.removeFromLeft(juce::jmin(listWidth, r.getWidth() / 3)));
    r.removeFromLeft(1);
    auto fields = r.removeFromBottom(wordsHeight).reduced(8, 4);
    expression.setBounds(fields.removeFromRight(46).withSizeKeepingCentre(40, 40));
    fields.removeFromRight(6);
    auto upper = fields.removeFromTop(25), lower = fields.removeFromBottom(25);
    wordsLabel.setBounds(upper.removeFromLeft(74));
    words.setBounds(upper);
    soundsLabel.setBounds(lower.removeFromLeft(74));
    sounds.setBounds(lower);
    lane->setBounds(r);
}

} // namespace

std::unique_ptr<Panel> createVocals(Shell& s) { return std::make_unique<VocalPanel>(s); }

} // namespace sonarium
