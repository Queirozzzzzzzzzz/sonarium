#include "audio/Slices.h"
#include "audio/effects/EqCurve.h"
#include "modules/Panels.h"
#include "modules/browser/Browser.h"
#include "project/Presets.h"
#include "ui/components/Controls.h"
#include "ui/components/DragItem.h"

namespace sonarium {
namespace {

constexpr int cellWidth = 62, cellHeight = 64, headerHeight = 29, groupTitle = 17;

struct Group { const char* title; std::vector<const char*> params; };

/** How parameters are arranged; devices not listed show one group. */
const std::map<juce::String, std::vector<Group>>& layouts() {
    static const std::map<juce::String, std::vector<Group>> all {
        { "sampler", { { "Sample", { "gain", "root", "tune", "reverse", "oneShot" } }, { "Range", { "start", "end" } }, { "Tone", { "cutoff" } }, { "Notes", { "mono", "glide" } }, { "Loop", { "loop", "loopStart", "loopFade" } }, { "Envelope", { "attack", "decay", "sustain", "release" } } } },
        { "slicer", { { "Slices", { "mode", "sensitivity", "parts" } }, { "Sound", { "gain", "tune", "reverse" } }, { "Shape", { "attack", "release", "gate" } } } },
        { "synth", { { "Oscillator 1", { "osc1Wave", "osc1Octave" } }, { "Oscillator 2", { "osc2Wave", "osc2Octave", "osc2Detune" } }, { "Blend", { "oscMix", "noise" } },
                     { "Unison", { "unison", "spread" } }, { "Filter", { "cutoff", "resonance", "envAmount", "drive" } },
                     { "Filter envelope", { "filterAttack", "filterDecay", "filterSustain", "filterRelease" } }, { "Output", { "gain" } },
                     { "Volume envelope", { "attack", "decay", "sustain", "release" } }, { "LFO", { "lfoRate", "lfoPitch", "lfoCutoff" } }, { "Notes", { "mono", "glide" } } } },
        { "fm", { { "Sound", { "algorithm", "spread", "touch", "gain" } }, { "Oscillator B", { "ratioB", "amountB", "decayB", "sustainB" } },
                  { "Oscillator C", { "ratioC", "amountC", "decayC", "sustainC", "feedback" } }, { "Volume envelope", { "attack", "decay", "sustain", "release" } },
                  { "LFO", { "lfoRate", "lfoPitch", "tremolo" } }, { "Notes", { "mono", "glide" } } } },
        { "eq", { { "Low", { "lowCut", "lowFreq", "lowGain" } }, { "Mid", { "midFreq", "midGain", "midQ" } }, { "High mid", { "highMidFreq", "highMidGain", "highMidQ" } }, { "High", { "highFreq", "highGain", "highCut" } } } },
    };
    return all;
}

/** Keys to try an instrument with. */
class PianoKeys : public juce::Component, public juce::SettableTooltipClient {
public:
    PianoKeys(Session& s, std::function<Id()> channelToPlay) : session(s), channel(std::move(channelToPlay)) { setTooltip("Play with the mouse. Lower on a key is louder"); }
    ~PianoKeys() override { release(); }
    void paint(juce::Graphics& g) override {
        const auto& t = Theme::of(*this);
        for (const bool black : { false, true })
            for (int key = first; key <= last; ++key)
                if (isBlackKey(key) == black) {
                    const auto r = boundsOf(key);
                    g.setGradientFill(black ? juce::ColourGradient::vertical(t.keyBlack.brighter(0.3f), 0.0f, t.keyBlack.darker(0.4f), r.getBottom())
                                            : juce::ColourGradient::vertical(t.keyWhite.darker(0.08f), 0.0f, t.keyWhite, r.getBottom()));
                    if (key == held)
                        g.setColour(t.accentBright);
                    g.fillRect(r);
                    g.setColour(t.frameLine);
                    g.drawRect(r, 0.8f);
                    if (key % 12 == 0) {
                        g.setColour(juce::Colour(0xff274057));
                        g.setFont(Theme::font(9.5f));
                        g.drawText(keyName(key), r.withTop(r.getBottom() - 13.0f), juce::Justification::centred);
                    }
                }
    }
    void mouseDown(const juce::MouseEvent& e) override { mouseDrag(e); }
    void mouseDrag(const juce::MouseEvent& e) override {
        const int key = keyAt(e.position);
        if (key == held)
            return;
        release();
        if (key >= 0) {
            held = key;
            playing = channel();
            session.playNote(playing, key, juce::jlimit(0.35f, 1.0f, e.position.y / (float) getHeight() + 0.15f), true);
        }
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override { release(); repaint(); }

private:
    static constexpr int first = 36, last = 84;
    static int whitesBelow(int key) { int n = 0; for (int k = first; k < key; ++k) n += ! isBlackKey(k); return n; }
    juce::Rectangle<float> boundsOf(int key) const {
        const float w = (float) getWidth() / (float) whitesBelow(last + 1), x = (float) whitesBelow(key) * w;
        return isBlackKey(key) ? juce::Rectangle<float>(x - w * 0.3f, 0.0f, w * 0.6f, (float) getHeight() * 0.6f) : juce::Rectangle<float>(x, 0.0f, w, (float) getHeight());
    }
    int keyAt(juce::Point<float> p) const {
        for (const bool black : { true, false })
            for (int key = first; key <= last; ++key)
                if (isBlackKey(key) == black && boundsOf(key).contains(p))
                    return key;
        return -1;
    }
    void release() {
        if (held >= 0)
            session.playNote(playing, held, 0.0f, false);
        held = -1;
    }
    Session& session;
    std::function<Id()> channel;
    Id playing = 0;
    int held = -1;
};

/** The spectrum of an equalizer's output, in dB for frequencies spaced evenly by ear. */
class Spectrum {
public:
    static constexpr int points = 180;
    static constexpr float floor = -84.0f;
    std::array<float, (size_t) points> levels;
    Spectrum() { levels.fill(floor); }

    /** Takes a new reading. Returns false if nothing visible changed. */
    bool update(const SpectrumTap& tap, double sampleRate) {
        tap.read(data.data());
        std::fill(data.begin() + SpectrumTap::size, data.end(), 0.0f);
        window.multiplyWithWindowingTable(data.data(), (size_t) SpectrumTap::size);
        fft.performFrequencyOnlyForwardTransform(data.data(), true);
        bool changed = false;
        for (int i = 0; i < points; ++i) {
            const float from = binAt((float) i - 0.5f, sampleRate), to = binAt((float) i + 0.5f, sampleRate);
            float peak = at(0.5f * (from + to)); // between two bins in the bass, the highest of many in the treble
            for (int b = (int) std::ceil(from); (float) b <= to; ++b)
                peak = juce::jmax(peak, at((float) b));
            const float db = juce::jmax(floor, juce::Decibels::gainToDecibels(peak * 2.0f / (float) SpectrumTap::size, floor));
            auto& level = levels[(size_t) i];
            const float shown = juce::jmax(db, level - 1.6f); // falls slowly, to be readable
            changed = changed || std::abs(shown - level) > 0.05f;
            level = shown;
        }
        return changed;
    }

private:
    static float binAt(float point, double sampleRate) { return (float) (20.0 * std::pow(1000.0, point / (points - 1)) * SpectrumTap::size / sampleRate); }
    float at(float bin) const {
        const int b = juce::jlimit(0, SpectrumTap::size / 2 - 1, (int) bin);
        const float f = juce::jlimit(0.0f, 1.0f, bin - (float) b);
        return data[(size_t) b] * (1.0f - f) + data[(size_t) b + 1] * f;
    }
    juce::dsp::FFT fft { 12 };
    juce::dsp::WindowingFunction<float> window { (size_t) SpectrumTap::size, juce::dsp::WindowingFunction<float>::hann }; // scaled so that a full sine reads 0 dB
    std::vector<float> data = std::vector<float>((size_t) SpectrumTap::size * 2);
};

/** By how much a compressor or limiter turns the sound down. */
class ReductionMeter : public juce::Component, public juce::SettableTooltipClient {
public:
    ReductionMeter() { setTooltip("Gain reduction: how much the sound is turned down now"); }
    void push(float db) {
        const float next = juce::jlimit(0.0f, range, juce::jmax(db, shown - 0.5f));
        if (std::abs(next - shown) > 0.02f || (next == 0.0f && shown > 0.0f)) {
            shown = next;
            repaint();
        }
    }
    void paint(juce::Graphics& g) override {
        const auto& t = Theme::of(*this);
        const auto r = getLocalBounds().toFloat();
        paint::lcd(g, r, t);
        auto inner = r.reduced(4.0f, 3.0f);
        const auto text = inner.removeFromRight(46.0f);
        const auto bar = inner.withSizeKeepingCentre(inner.getWidth(), 7.0f);
        g.setColour(t.lcdDim.withAlpha(0.3f));
        g.fillRoundedRectangle(bar, 2.0f);
        g.setColour(t.accentBright);
        g.fillRoundedRectangle(bar.withTrimmedLeft(bar.getWidth() * (1.0f - shown / range)), 2.0f); // grows from the right, as the sound gets quieter
        g.setColour(t.lcdText);
        g.setFont(Theme::font(10.5f));
        g.drawText((shown > 0.05f ? "-" : "") + juce::String(shown, 1) + " dB", text, juce::Justification::centredRight);
    }

private:
    static constexpr float range = 24.0f;
    float shown = 0.0f;
};

class Editor : public Panel, public juce::DragAndDropTarget {
public:
    Editor(Shell& s, Id deviceId) : Panel(s), id(deviceId), type(findDeviceType(device()->type)), keys(session, [this] { const auto* c = channel(); return c != nullptr ? c->id : 0; }) {
        setOpaque(true);
        jassert(type != nullptr);
        presets.setTooltip("Load or save a preset");
        presets.setComponentID("presets");
        presets.onClick = [this] { showPresets(); };
        addAndMakeVisible(presets);
        previousPreset.onClick = [this] { stepPreset(-1); };
        nextPreset.onClick = [this] { stepPreset(1); };
        addAndMakeVisible(previousPreset);
        addAndMakeVisible(nextPreset);
        nextPreset.setComponentID("nextPreset");
        loadPresets();
        power.setTooltip("Turn the effect on or off");
        power.onClick = [this] { session.run("device.set", makeArgs({ { "device", id }, { "enabled", ! device()->enabled } })); };
        if (type->kind == DeviceType::Kind::effect)
            addAndMakeVisible(power);
        else
            addAndMakeVisible(keys);
        if (type->kind == DeviceType::Kind::instrument) {
            pitch.setTooltip("Pitch of the channel, in semitones");
            pitch.onChange = [this](float v, const juce::String& key) { if (const auto* c = channel()) session.run("channel.set", makeArgs({ { "channel", c->id }, { "pitch", v } }), key); };
            pitch.onMenu = [this](juce::PopupMenu& m) { if (const auto* c = channel()) shell.addControlItems(m, c->id, pitchSpec().id); };
            addAndMakeVisible(pitch);
        }
        if (usesSample() || type->id == "eq")
            addAndMakeVisible(display);
        display.setComponentID("deviceDisplay");
        if (type->id == "sampler")
            display.setTooltip("Click to hear the sound. Drag the markers to set where it starts, ends and loops");
        if (type->id == "slicer") {
            toPattern.setTooltip("Adds notes that play the loop in the current pattern, in time with the project");
            toPattern.onClick = [this] { if (const auto* c = channel()) session.sliceToPattern(c->id); };
            addAndMakeVisible(toPattern);
        }
        if (reducesGain())
            addAndMakeVisible(reduction);
        if (device()->hasSidechain()) {
            listenTo.setTitle("Listen to");
            listenTo.setTooltip("Sidechain: the track whose level controls this compressor, such as a kick that ducks a bass");
            listenTo.setWantsKeyboardFocus(false);
            listenTo.onChange = [this] { session.run("device.set", makeArgs({ { "device", id }, { "sidechain", listenTo.getSelectedId() - 1 } })); };
            addAndMakeVisible(listenTo);
        }
        for (size_t i = 0; i < type->params.size(); ++i)
            createControl((int) i);
        layout();
        refresh();
    }
    ~Editor() override {
        if (auto* state = session.audioEngine().effectState(id))
            state->tap.watched = false;
    }

    juce::String panelTitle() const override {
        if (const auto* c = channel())
            return c->name + " - " + type->name;
        for (const auto& t : session.project().mixer)
            for (const auto& e : t.effects)
                if (e.id == id)
                    return t.name + " - " + type->name;
        return type->name;
    }
    void projectChanged(const Project&, const Project&) override { refresh(); }
    void samplesChanged() override { display.repaint(); }
    void frame() override {
        auto* state = session.audioEngine().effectState(id);
        if (state == nullptr)
            return;
        if (reducesGain()) {
            if (auto* meter = state->effect->reductionMeter())
                reduction.push(meter->take());
        } else if (type->id == "eq") {
            state->tap.watched = true; // set again each time, as the state may be a new one
            if ((++frames & 1) == 0 && spectrum.update(state->tap, session.audioEngine().sampleRate()))
                display.repaint();
        }
    }

    void paint(juce::Graphics& g) override {
        const auto& t = theme();
        g.fillAll(t.surfaceSunken);
        paint::toolbar(g, getLocalBounds().withHeight(headerHeight), t);
        g.setFont(Theme::font(11.5f));
        g.setColour(t.textMuted);
        const bool instrument = type->kind == DeviceType::Kind::instrument;
        if (instrument) {
            g.setColour(t.text);
            g.drawText("Pitch", juce::Rectangle<int>(34, 0, 34, headerHeight), juce::Justification::centredLeft);
            g.setColour(t.textMuted);
        }
        if (! reducesGain()) // the meter takes the space
            g.drawText(type->description, getLocalBounds().withHeight(headerHeight).withTrimmedLeft(instrument ? 76 : 38).withTrimmedRight(type->id == "slicer" ? 264 : 152), juce::Justification::centredLeft);
        for (const auto& box : boxes) {
            const auto r = box.area.toFloat();
            g.setColour(t.surface);
            g.fillRoundedRectangle(r, t.radius);
            g.setColour(t.line);
            g.drawRoundedRectangle(r.reduced(0.5f), t.radius, 1.0f);
            g.setFont(Theme::font(11.0f, true));
            g.setColour(t.accent);
            g.drawText(box.title, box.area.withHeight(groupTitle).withTrimmedLeft(7), juce::Justification::centredLeft);
        }
        g.setFont(Theme::font(10.5f));
        g.setColour(t.text);
        for (const auto& c : controls)
            g.drawFittedText(c.label, c.cell.withTop(c.cell.getBottom() - 15), juce::Justification::centred, 1, 0.75f);
    }

    bool isInterestedInDragSource(const SourceDetails& d) override {
        const auto item = DragItem::from(d);
        return usesSample() && item && item->type == DragItem::Type::sample;
    }
    void itemDropped(const SourceDetails& d) override {
        if (const auto* c = channel())
            session.run("channel.set", makeArgs({ { "channel", c->id }, { "sample", DragItem::from(d)->value } }));
    }

private:
    bool reducesGain() const { return type->id == "compressor" || type->id == "limiter" || type->id == "gate"; }
    bool usesSample() const { return type->id == "sampler" || type->id == "slicer"; }

    /** The waveform of a sampler or the curve of an equalizer. */
    struct Display : juce::Component, juce::SettableTooltipClient {
        explicit Display(Editor& e) : editor(e) {}
        void paint(juce::Graphics& g) override {
            const auto& t = Theme::of(*this);
            const auto r = getLocalBounds().toFloat();
            paint::lcd(g, r, t);
            const auto* d = editor.device();
            if (d == nullptr)
                return;
            editor.type->id == "eq" ? paintCurve(g, *d, r.reduced(3.0f), t) : paintSample(g, *d, r.reduced(5.0f), t);
        }
        void paintCurve(juce::Graphics& g, const Device& d, juce::Rectangle<float> r, const Theme& t) {
            const auto xOf = [&](double hz) { return r.getX() + r.getWidth() * (float) (std::log(hz / 20.0) / std::log(1000.0)); };
            const auto yOf = [&](float db) { return r.getCentreY() - db / 21.0f * r.getHeight() * 0.5f; };
            g.setFont(Theme::font(9.5f));
            for (double hz : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 }) {
                g.setColour(t.lcdDim.withAlpha(0.25f));
                g.fillRect(xOf(hz), r.getY(), 1.0f, r.getHeight());
                g.setColour(t.lcdDim);
                g.drawText(hz >= 1000.0 ? juce::String(hz / 1000.0, 0) + "k" : juce::String(hz, 0), juce::Rectangle<float>(xOf(hz) + 2.0f, r.getBottom() - 12.0f, 30.0f, 11.0f), juce::Justification::centredLeft);
            }
            for (float db : { -12.0f, 0.0f, 12.0f }) {
                g.setColour(t.lcdDim.withAlpha(db == 0.0f ? 0.6f : 0.25f));
                g.fillRect(r.getX(), yOf(db), r.getWidth(), 1.0f);
            }
            juce::Path heard;
            heard.startNewSubPath(r.getBottomLeft());
            for (int i = 0; i < Spectrum::points; ++i)
                heard.lineTo(r.getX() + r.getWidth() * (float) i / (float) (Spectrum::points - 1),
                             juce::jmap(juce::jmin(0.0f, editor.spectrum.levels[(size_t) i] + 6.0f), Spectrum::floor, 0.0f, r.getBottom(), r.getY()));
            heard.lineTo(r.getBottomRight());
            heard.closeSubPath();
            g.setGradientFill(juce::ColourGradient::vertical(t.lcdText.withAlpha(0.45f), r.getY(), t.lcdText.withAlpha(0.12f), r.getBottom()));
            g.fillPath(heard);
            juce::Path curve;
            for (float x = r.getX(); x <= r.getRight(); x += 1.5f) {
                const double hz = 20.0 * std::pow(1000.0, (x - r.getX()) / r.getWidth());
                const float y = juce::jlimit(r.getY(), r.getBottom(), yOf(eqResponse(d.params.data(), 48000.0, hz)));
                x == r.getX() ? curve.startNewSubPath(x, y) : curve.lineTo(x, y);
            }
            auto fill = curve;
            fill.lineTo(r.getRight(), yOf(0.0f));
            fill.lineTo(r.getX(), yOf(0.0f));
            fill.closeSubPath();
            g.setColour(t.accentBright.withAlpha(0.25f));
            g.fillPath(fill);
            g.setColour(t.lcdText);
            g.strokePath(curve, juce::PathStrokeType(1.8f));
        }
        void paintSample(juce::Graphics& g, const Device& d, juce::Rectangle<float> r, const Theme& t) {
            const auto* c = editor.channel();
            const auto* sample = c != nullptr ? editor.session.project().findSample(c->sample) : nullptr;
            const auto data = sample != nullptr ? editor.session.samples().get(sample->path) : nullptr;
            g.setFont(Theme::font(11.0f));
            g.setColour(t.lcdDim);
            if (sample == nullptr) {
                g.drawText("Drop a sound here, or click to choose one", r, juce::Justification::centred);
                return;
            }
            if (data == nullptr) {
                g.drawText(editor.session.samples().state(sample->path) == SampleLibrary::State::missing ? sample->name + " was not found. Click to locate it" : "Loading...", r, juce::Justification::centred);
                return;
            }
            if (editor.type->id == "slicer") {
                paintSlices(g, *data, d, r, t);
                return;
            }
            const bool reversed = d.params[sampler::reverse] > 0.5f;
            drawWaveform(g, r, *data, reversed ? 1.0 : 0.0, reversed ? 0.0 : 1.0, t.lcdText.withAlpha(0.9f));
            const auto xOf = [&](int param) { return r.getX() + r.getWidth() * d.params[(size_t) param]; };
            if (d.params[sampler::loop] > 0.5f && xOf(sampler::loopStart) < xOf(sampler::end)) {
                g.setColour(t.accentBright.withAlpha(0.22f));
                g.fillRect(r.withLeft(xOf(sampler::loopStart)).withRight(xOf(sampler::end)));
            }
            g.setColour(juce::Colours::black.withAlpha(0.45f));
            g.fillRect(r.withRight(xOf(sampler::start)));
            g.fillRect(r.withLeft(juce::jmax(xOf(sampler::start), xOf(sampler::end))));
            for (const int param : markers(d)) {
                g.setColour(param == sampler::loopStart ? t.accentBright : t.playhead);
                const float x = juce::jmin(xOf(param), r.getRight() - 1.5f);
                g.fillRect(x, r.getY(), 1.5f, r.getHeight());
                const float side = param == sampler::end ? -6.0f : 7.5f; // a flag at the foot, to take hold of
                juce::Path flag;
                flag.addTriangle(x + (side > 0 ? 0.0f : 1.5f), r.getBottom() - 9.0f, x + side, r.getBottom() - 4.5f, x + (side > 0 ? 0.0f : 1.5f), r.getBottom());
                g.fillPath(flag);
            }
            const auto label = sample->name + "   " + juce::String(data->seconds(), 2) + " s";
            const auto tag = juce::Rectangle<float>(r.getX(), r.getY(), (float) juce::GlyphArrangement::getStringWidthInt(Theme::font(11.0f), label) + 12.0f, 16.0f);
            g.setColour(t.lcdTop.withAlpha(0.75f));
            g.fillRoundedRectangle(tag, 3.0f);
            g.setColour(t.lcdText);
            g.drawText(label, tag, juce::Justification::centred);
        }
        void paintSlices(juce::Graphics& g, const SampleData& data, const Device& d, juce::Rectangle<float> r, const Theme& t) {
            drawWaveform(g, r, data, 0.0, 1.0, t.lcdText.withAlpha(0.9f));
            const auto slices = slicesFor(data, d.params);
            g.setFont(Theme::font(9.5f));
            for (int i = 0; i < slices.count; ++i) {
                const float x = r.getX() + r.getWidth() * (float) slices.starts[(size_t) i] / (float) data.length();
                const float next = r.getX() + r.getWidth() * (float) slices.starts[(size_t) i + 1] / (float) data.length();
                if (i == held) {
                    g.setColour(t.accentBright.withAlpha(0.35f));
                    g.fillRect(juce::Rectangle<float>(x, r.getY(), next - x, r.getHeight()));
                }
                g.setColour(t.playhead.withAlpha(0.9f));
                g.fillRect(x, r.getY(), 1.2f, r.getHeight());
                if (next - x > 22.0f)
                    g.drawText(keyName(firstSliceKey + i), juce::Rectangle<float>(x + 3.0f, r.getY(), 30.0f, 11.0f), juce::Justification::centredLeft);
            }
        }
        /** The markers over the waveform of a sampler, as indexes of its parameters. */
        static std::vector<int> markers(const Device& d) {
            if (d.params[sampler::loop] > 0.5f)
                return { sampler::start, sampler::end, sampler::loopStart };
            return { sampler::start, sampler::end };
        }
        int markerAt(float x) const {
            const auto* d = editor.device();
            if (d == nullptr || d->type != "sampler" || editor.channel() == nullptr || editor.channel()->sample == 0)
                return -1;
            int nearest = -1;
            float best = 6.0f;
            for (const int param : markers(*d)) {
                const float distance = std::abs(5.0f + ((float) getWidth() - 10.0f) * d->params[(size_t) param] - x);
                if (distance < best || (distance == best && x < (float) getWidth() * 0.5f && param == sampler::end)) {
                    best = distance;
                    nearest = param;
                }
            }
            return nearest;
        }
        void mouseMove(const juce::MouseEvent& e) override { setMouseCursor(markerAt(e.position.x) >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor); }
        void mouseDrag(const juce::MouseEvent& e) override {
            const auto* d = editor.device();
            if (marker < 0 || d == nullptr)
                return;
            float value = juce::jlimit(0.0f, 1.0f, (e.position.x - 5.0f) / juce::jmax(1.0f, (float) getWidth() - 10.0f));
            const float start = d->params[sampler::start], end = d->params[sampler::end];
            if (marker == sampler::end)
                value = juce::jmax(value, start + 0.001f);
            else
                value = juce::jmin(value, end - 0.001f);
            editor.setParam(editor.type->params[(size_t) marker].id, value, gesture);
        }
        void mouseUp(const juce::MouseEvent&) override {
            marker = -1;
            if (held >= 0)
                editor.session.playNote(playing, firstSliceKey + held, 0.0f, false);
            held = -1;
            repaint();
        }
        void mouseDown(const juce::MouseEvent& e) override {
            if (! editor.usesSample())
                return;
            if (! e.mods.isPopupMenu() && (marker = markerAt(e.position.x)) >= 0) {
                gesture = editor.session.newGesture();
                return;
            }
            const auto* c = editor.channel();
            const auto* sample = c != nullptr ? editor.session.project().findSample(c->sample) : nullptr;
            const auto data = sample != nullptr ? editor.session.samples().get(sample->path) : nullptr;
            if (editor.type->id == "slicer" && data != nullptr && ! e.mods.isPopupMenu()) { // hear one piece
                const auto slices = slicesFor(*data, editor.device()->params);
                const int at = (int) ((e.position.x - 5.0f) / juce::jmax(1.0f, (float) getWidth() - 10.0f) * (float) data->length());
                held = 0;
                while (held + 1 < slices.count && slices.starts[(size_t) held + 1] <= at)
                    ++held;
                playing = c->id;
                editor.session.playNote(playing, firstSliceKey + held, 0.9f, true);
                repaint();
                return;
            }
            if (! e.mods.isPopupMenu() && sample != nullptr && editor.session.samples().get(sample->path) != nullptr)
                editor.session.previewSample(sample->path);
            else
                editor.chooseSample();
        }
        Editor& editor;
        Id playing = 0;
        int held = -1, marker = -1;
        juce::String gesture;
    };

    struct Control { std::unique_ptr<juce::Component> component; juce::String label; juce::Rectangle<int> cell; std::function<void(float)> update; };
    struct Box { juce::String title; juce::Rectangle<int> area; };

    const Device* device() const { return session.project().findDevice(id); }
    const Channel* channel() const {
        for (const auto& c : session.project().channels)
            if (c.instrument.id == id)
                return &c;
        return nullptr;
    }
    Id ownTrack() const {
        for (const auto& t : session.project().mixer)
            if (findById(t.effects, id) != nullptr)
                return t.id;
        return 0;
    }
    void setParam(const juce::String& name, float value, const juce::String& key) {
        auto* params = new juce::DynamicObject();
        params->setProperty(name, value);
        session.run("device.set", makeArgs({ { "device", id }, { "params", juce::var(params) } }), key);
    }

    void createControl(int index) {
        const auto& spec = type->params[(size_t) index];
        Control control;
        control.label = spec.name;
        if (spec.scale == ParamSpec::Scale::choice && spec.choices[0] == "Off" && spec.choices.size() == 2) {
            auto button = std::make_unique<juce::ToggleButton>();
            auto* raw = button.get();
            raw->setTitle(spec.name);
            raw->setWantsKeyboardFocus(false);
            raw->onClick = [this, raw, name = spec.id] { setParam(name, raw->getToggleState() ? 1.0f : 0.0f, {}); };
            control.update = [raw](float v) { raw->setToggleState(v > 0.5f, juce::dontSendNotification); };
            control.component = std::move(button);
        } else if (spec.scale == ParamSpec::Scale::choice) {
            auto box = std::make_unique<juce::ComboBox>();
            auto* raw = box.get();
            raw->setTitle(spec.name);
            raw->setWantsKeyboardFocus(false);
            raw->addItemList(spec.choices, 1);
            raw->onChange = [this, raw, name = spec.id] { setParam(name, (float) raw->getSelectedItemIndex(), {}); };
            control.update = [raw](float v) { raw->setSelectedItemIndex(juce::roundToInt(v), juce::dontSendNotification); };
            control.component = std::move(box);
        } else {
            auto knob = std::make_unique<ValueControl>(ValueControl::Style::knob, spec);
            auto* raw = knob.get();
            raw->onChange = [this, name = spec.id](float v, const juce::String& key) { setParam(name, v, key); };
            raw->onMenu = [this, name = spec.id](juce::PopupMenu& m) { shell.addControlItems(m, id, name); };
            control.update = [raw](float v) { raw->setValue(v); };
            control.component = std::move(knob);
        }
        addAndMakeVisible(*control.component);
        controls.push_back(std::move(control));
    }

    /** Fills rows with groups up to a comfortable width, then sizes the window to fit. */
    void layout() {
        std::vector<Group> groups;
        if (const auto found = layouts().find(type->id); found != layouts().end()) {
            groups = found->second;
        } else {
            Group all { "", {} };
            for (const auto& p : type->params)
                all.params.push_back(p.id.toRawUTF8());
            groups.push_back(all);
        }
        const int maxWidth = type->id == "synth" || type->id == "fm" ? 640 : 760, top = headerHeight + 6;
        int x = 6, y = top, width = 0;
        if (display.isVisible() && display.getParentComponent() != nullptr)
            y += 96;
        const int rowHeight = cellHeight + groupTitle + 4;
        for (const auto& group : groups) {
            const int w = (int) group.params.size() * cellWidth + 8;
            if (x > 6 && x + w > maxWidth) {
                x = 6;
                y += rowHeight + 5;
            }
            boxes.push_back({ group.title, { x, y, w, rowHeight } });
            int cx = x + 4;
            for (const auto* name : group.params) {
                auto& c = controls[(size_t) type->indexOf(name)];
                c.cell = { cx, y + groupTitle, cellWidth, cellHeight };
                const auto space = c.cell.withTrimmedBottom(16);
                if (dynamic_cast<ValueControl*>(c.component.get()) != nullptr)
                    c.component->setBounds(space.withSizeKeepingCentre(42, 42));
                else if (dynamic_cast<juce::ToggleButton*>(c.component.get()) != nullptr)
                    c.component->setBounds(space.withSizeKeepingCentre(20, 22));
                else
                    c.component->setBounds(space.withSizeKeepingCentre(cellWidth - 2, 22));
                cx += cellWidth;
            }
            x += w + 5;
            width = juce::jmax(width, x);
        }
        width = juce::jmax(width + 1, listenTo.getParentComponent() != nullptr ? 480 : 360);
        y += rowHeight + 6;
        if (keys.getParentComponent() != nullptr) {
            keys.setBounds(6, y, width - 12, 54);
            y += 60;
        }
        display.setBounds(6, top, width - 12, 90);
        power.setBounds(6, 3, 24, 23);
        pitch.setBounds(6, 2, 25, 25);
        presets.setBounds(width - 126, 3, 120, 23);
        previousPreset.setBounds(width - 146, 2, 19, 13);
        nextPreset.setBounds(width - 146, 14, 19, 13);
        toPattern.setBounds(width - 258, 3, 106, 23);
        listenTo.setBounds(width - 302, 3, 150, 23);
        reduction.setBounds(36, 5, (listenTo.getParentComponent() != nullptr ? width - 308 : width - 152) - 36, 19);
        setSize(width, y);
    }

    void refresh() {
        const auto* d = device();
        if (d == nullptr || d->type != type->id)
            return;
        for (size_t i = 0; i < controls.size(); ++i)
            controls[i].update(d->params[i]);
        if (const auto* c = channel())
            pitch.setValue(c->pitch);
        const int preset = currentPreset();
        presets.setButtonText(preset >= 0 ? known[(size_t) preset].preset.name : juce::String("Presets"));
        power.setToggleState(d->enabled, juce::dontSendNotification);
        if (d->hasSidechain()) {
            listenTo.clear(juce::dontSendNotification);
            listenTo.addItem("Listen to this track", 1); // ids are shifted by one, since 0 means nothing
            for (const auto& t : session.project().mixer)
                if (findById(t.effects, id) == nullptr && (d->sidechain == t.id || ! edit::createsFeedback(session.project(), t.id, ownTrack())))
                    listenTo.addItem("Listen to " + t.name, t.id + 1);
            listenTo.setSelectedId(d->sidechain + 1, juce::dontSendNotification);
        }
        display.repaint();
    }

    void loadPresets() {
        known.clear();
        for (auto& p : Presets::list(type->id)) {
            auto copy = *device();
            edit::applyParams(copy, Presets::argsFor(copy, p)["params"]);
            known.push_back({ std::move(p), std::move(copy.params) });
        }
    }
    /** The preset whose settings are in use, or -1. */
    int currentPreset() const {
        const auto found = std::find_if(known.begin(), known.end(), [d = device()](const Known& k) { return k.params == d->params; });
        return found != known.end() ? (int) (found - known.begin()) : -1;
    }
    void stepPreset(int direction) {
        const int count = (int) known.size(), now = currentPreset() >= 0 ? currentPreset() : lastPreset;
        if (count == 0)
            return;
        lastPreset = now < 0 ? (direction > 0 ? 0 : count - 1) : (now + direction + count) % count;
        session.run("device.set", Presets::argsFor(*device(), known[(size_t) lastPreset].preset), "presets" + juce::String(id)); // trying several is one undo step
    }

    void showPresets() {
        juce::PopupMenu menu;
        loadPresets(); // another window may have saved one
        const auto all = Presets::list(type->id);
        bool separated = false;
        for (const auto& p : all) {
            if (p.file != juce::File() && ! std::exchange(separated, true))
                menu.addSeparator();
            menu.addItem(p.name, true, p.name == presets.getButtonText(), [this, p] { session.run("device.set", Presets::argsFor(*device(), p)); });
        }
        menu.addSeparator();
        menu.addItem("Reset all", [this] { session.run("device.set", Presets::argsFor(*device(), {})); });
        menu.addItem("Save as preset...", [this] {
            askForText(presets, "Preset name", {}, [this](const juce::String& name) {
                const auto result = Presets::save(*device(), name);
                loadPresets();
                refresh();
                session.post(result.failed() ? result.getErrorMessage() : "Saved preset " + name, result.failed());
            });
        });
        if (separated) {
            juce::PopupMenu remove;
            for (const auto& p : all)
                if (p.file != juce::File())
                    remove.addItem(p.name, [this, file = p.file] { file.moveToTrash(); loadPresets(); refresh(); });
            menu.addSubMenu("Delete preset", remove);
        }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(presets));
    }

    void chooseSample() {
        chooser = std::make_unique<juce::FileChooser>("Choose a sound", juce::File(), session.samples().supportedWildcard());
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& f) {
            if (const auto* c = channel(); c != nullptr && f.getResult() != juce::File())
                session.run("channel.set", makeArgs({ { "channel", c->id }, { "sample", f.getResult().getFullPathName() } }));
        });
    }

    const Id id;
    const DeviceType* type;
    ValueControl pitch { ValueControl::Style::knob, pitchSpec() };
    ToolButton power { "Power", Icon::power, "Turn the effect on or off" };
    struct Known { Presets::Preset preset; std::vector<float> params; };
    std::vector<Known> known;
    int lastPreset = -1;
    ToolButton previousPreset { "Previous preset", Icon::up, "Previous preset" }, nextPreset { "Next preset", Icon::down, "Next preset" };
    juce::TextButton presets { "Presets" }, toPattern { "Add to pattern" };
    juce::ComboBox listenTo;
    Spectrum spectrum;
    int frames = 0;
    ReductionMeter reduction;
    Display display { *this };
    PianoKeys keys;
    std::vector<Control> controls;
    std::vector<Box> boxes;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace

std::unique_ptr<Panel> createDeviceEditor(Shell& s, Id device) { return std::make_unique<Editor>(s, device); }

} // namespace sonarium
